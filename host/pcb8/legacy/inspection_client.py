"""V0.9 request binding, status polling and CRC-protected JSON retrieval."""
from dataclasses import replace
import json
import struct
import time
import zlib

from protocol import Packet, Uploader, ProtocolError, ACK, READ_DATA

INSPECT_BEGIN, INSPECT_STATUS, REPORT_READ, REPORT_ACK = 16, 17, 18, 19
REQUEST = struct.Struct('<IIIIIHBBIHHHH')
SNAPSHOT = struct.Struct('<IIIIIIII')
STATES = ['IDLE', 'CONFIGURING', 'RUNNING', 'SUCCESS', 'INVALID', 'OVERFLOW', 'DMA_ERROR']


class InspectionClient(Uploader):
    def snapshot(self, packet):
        response = self.exchange(packet)
        if len(response.payload) != SNAPSHOT.size:
            raise ProtocolError('Invalid inspection snapshot length')
        request_id, task_id, state, cleanup, length, crc, flags, reserved = SNAPSHOT.unpack(response.payload)
        if reserved or state >= len(STATES):
            raise ProtocolError('Invalid inspection snapshot fields')
        return dict(request_id=request_id, task_id=task_id, state=STATES[state],
                    cleanup_pending=bool(cleanup), report_length=length, report_crc=crc,
                    extension=flags & 0xffffff00, locked=bool(flags & 1), report_ready=bool(flags & 2),
                    acknowledged=bool(flags & 4), report_error=bool(flags & 8))

    def make_request(self, request_id, golden, test, threshold, mode, timeout_ms=30000,
                     min_area=None, max_area=0, allowed_count=None):
        if (min_area is None) != (allowed_count is None):
            raise ValueError('Specify both min_area and allowed_count to enable the decision policy')
        if not (1 <= request_id <= 0xffffffff and threshold == 32 and mode == 1 and
                1 <= timeout_ms <= 0x7fffffff and 0 <= max_area <= 65535):
            raise ValueError('Invalid inspection configuration')
        enabled = min_area is not None
        if enabled and not (1 <= min_area <= 65535 and 0 <= allowed_count <= 256 and
                            (not max_area or max_area >= min_area)):
            raise ValueError('Invalid decision policy')
        payload = REQUEST.pack(request_id, golden['transfer_id'], test['transfer_id'],
                               int(golden['sdram_crc32'], 16), int(test['sdram_crc32'], 16),
                               threshold, mode, int(enabled), timeout_ms,
                               min_area or 1, max_area, allowed_count or 0, 0)
        if not hasattr(self, 'expected_dimensions'):
            self.expected_dimensions = {}
        self.expected_dimensions[payload] = (golden['width'], golden['height'])
        return Packet(INSPECT_BEGIN, 0, request_id, sequence=1, payload=payload)

    def retrieve(self, request, snapshot, wait_seconds=40, poll_interval=0.05):
        deadline = self.clock() + wait_seconds
        status = Packet(INSPECT_STATUS, 0, request.transfer, sequence=2)
        while not snapshot['report_ready']:
            if snapshot['report_error']:
                raise ProtocolError('FPGA report buffer/serialization error; task remains locked')
            if self.clock() >= deadline:
                raise ProtocolError(f'Inspection wait timeout; retained hardware state {snapshot}')
            if poll_interval:
                time.sleep(poll_interval)
            snapshot = self.snapshot(status)
            if snapshot['request_id'] != request.transfer:
                raise ProtocolError('Task ownership changed')
        if not 0 < snapshot['report_length'] <= 65536:
            raise ProtocolError('Invalid report length')
        raw = bytearray()
        for offset in range(0, snapshot['report_length'], self.chunk_size):
            count = min(self.chunk_size, snapshot['report_length'] - offset)
            packet = Packet(REPORT_READ, 0, request.transfer, sequence=3 + offset // self.chunk_size,
                            offset=offset, payload=struct.pack('<H', count))
            response = self.exchange(packet)
            if (response.offset != offset or len(response.payload) != count or
                    response.total != snapshot['report_length'] or response.image_crc != snapshot['report_crc']):
                raise ProtocolError('Report chunk metadata mismatch')
            raw.extend(response.payload)
        if zlib.crc32(raw) != snapshot['report_crc']:
            raise ProtocolError('Whole report CRC mismatch')
        report = json.loads(raw)
        if report['task_id'] != snapshot['task_id'] or report['status'] != snapshot['state']:
            raise ProtocolError('Report task/status mismatch')
        fields = REQUEST.unpack(request.payload)
        if (report['threshold'] != fields[5] or
                report['morphology'] != ('DILATION' if fields[6] else 'EROSION')):
            raise ProtocolError('Report configuration mismatch')
        if report['image'] != dict(width=self.expected_dimensions[request.payload][0], height=self.expected_dimensions[request.payload][1],
                                   golden_address=0x01000000, test_address=0x01100000):
            raise ProtocolError('Report image dimensions/addresses mismatch')
        if report['policy'] != dict(enabled=bool(fields[7]), min_area=fields[9],
                                    max_area=fields[10], allowed_count=fields[11]):
            raise ProtocolError('Report decision policy mismatch')
        return report, snapshot

    def acknowledge(self, request_id, crc):
        packet = Packet(REPORT_ACK, 0, request_id, sequence=0xfffffffe,
                        payload=struct.pack('<I', crc))
        snapshot = self.snapshot(packet)
        if snapshot['locked'] or not snapshot['acknowledged']:
            raise ProtocolError('Image lock remains held after report acknowledgement')
        return snapshot
