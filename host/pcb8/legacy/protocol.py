"""PCB8 v1 framing, stop-and-wait upload and verified SDRAM readback."""
from dataclasses import dataclass, replace
import secrets
import struct
import time
import zlib

BEGIN, DATA, END, STATUS, READ, ABORT = range(1, 7)
ACK, NACK, READ_DATA = 128, 129, 130
EMPTY, RECEIVING, VALID = range(3)
HEADER = struct.Struct('<4sBBBBIIHHHHIII')
MAX_PAYLOAD = 256
ERRORS = ['OK', 'VERSION', 'FORMAT', 'CRC', 'SEQUENCE', 'STATE', 'SIZE',
          'RANGE', 'MEMORY', 'TIMEOUT', 'BUSY']


class ProtocolError(RuntimeError):
    pass


@dataclass(frozen=True)
class Packet:
    opcode: int
    image: int
    transfer: int = 0
    sequence: int = 0
    width: int = 0
    height: int = 0
    offset: int = 0
    total: int = 0
    image_crc: int = 0
    payload: bytes = b''
    status: int = 0


def encode(packet):
    if len(packet.payload) > MAX_PAYLOAD:
        raise ValueError('Packet payload exceeds 256 bytes')
    header = HEADER.pack(b'PCB8', 1, packet.opcode, packet.image, packet.status,
                         packet.transfer, packet.sequence, packet.width, packet.height,
                         len(packet.payload), 0, packet.offset, packet.total, packet.image_crc)
    raw = header + packet.payload
    raw += struct.pack('<I', zlib.crc32(raw))
    escaped = bytearray(b'\x7e')
    for byte in raw:
        if byte in (0x7d, 0x7e):
            escaped.extend((0x7d, byte ^ 0x20))
        else:
            escaped.append(byte)
    escaped.append(0x7e)
    return bytes(escaped)


def decode(raw):
    if len(raw) < HEADER.size + 4:
        raise ProtocolError('Short packet')
    fields = HEADER.unpack_from(raw)
    magic, version, opcode, image, status, transfer, sequence, width, height, length, reserved, offset, total, crc = fields
    if magic != b'PCB8' or version != 1 or reserved or length > MAX_PAYLOAD:
        raise ProtocolError('Invalid header')
    if len(raw) != HEADER.size + length + 4:
        raise ProtocolError('Invalid packet length')
    if zlib.crc32(raw[:-4]) != struct.unpack_from('<I', raw, len(raw) - 4)[0]:
        raise ProtocolError('Packet CRC mismatch')
    return Packet(opcode, image, transfer, sequence, width, height, offset, total, crc,
                  raw[HEADER.size:-4], status)


class Decoder:
    def __init__(self):
        self.buffer = bytearray()
        self.active = False
        self.escaped = False
        self.dropping = False

    def feed(self, data):
        packets = []
        for byte in data:
            if byte == 0x7e:
                if self.active and self.buffer and not self.escaped and not self.dropping:
                    try:
                        packets.append(decode(self.buffer))
                    except ProtocolError:
                        pass  # A corrupt response is retried by the stop-and-wait sender.
                self.buffer.clear()
                self.active = True
                self.escaped = self.dropping = False
            elif self.active and not self.dropping:
                if self.escaped:
                    self.buffer.append(byte ^ 0x20)
                    self.escaped = False
                elif byte == 0x7d:
                    self.escaped = True
                else:
                    self.buffer.append(byte)
                if len(self.buffer) > HEADER.size + MAX_PAYLOAD + 4:
                    self.dropping = True
        return packets


def validate_image(width, height, data):
    if not (7 <= width <= 640 and 7 <= height <= 640):
        raise ValueError('Image width and height must each be 7..640')
    if len(data) != width * height or len(data) > 409600:
        raise ValueError('Expected tightly packed 8-bit grayscale pixels')


class Uploader:
    def __init__(self, transport, timeout=5.0, retries=3, chunk_size=256,
                 progress=None, clock=time.monotonic):
        if timeout <= 0 or retries < 0 or not 1 <= chunk_size <= MAX_PAYLOAD:
            raise ValueError('Invalid timeout, retries or chunk size')
        # Keep the worst stop-and-wait retry interval inside the receiver timeout.
        if timeout * (retries + 1) >= 30:
            raise ValueError('ACK timeout 脳 attempts must be less than 30 seconds')
        self.transport = transport
        self.timeout = timeout
        self.retries = retries
        self.chunk_size = chunk_size
        self.progress = progress
        self.clock = clock
        self.decoder = Decoder()

    def exchange(self, request, frame=None):
        if frame is None:
            frame = encode(request)
        for attempt in range(self.retries + 1):
            written = self.transport.write(frame)
            if written != len(frame):
                raise ProtocolError('Short serial write')
            deadline = self.clock() + self.timeout
            retry = False
            while self.clock() < deadline:
                for response in self.decoder.feed(self.transport.read(128)):
                    if response.image != request.image or response.sequence != request.sequence:
                        continue
                    if request.opcode != STATUS and response.transfer != request.transfer:
                        continue
                    if response.opcode == NACK:
                        if response.status in (2, 3) and request.image != 0:
                            retry = True
                            break
                        error = ERRORS[response.status] if response.status < len(ERRORS) else 'UNKNOWN'
                        raise ProtocolError(f'FPGA NACK {error}, image={request.image}, sequence={request.sequence}')
                    expected = READ_DATA if request.opcode in (READ, 18) else ACK
                    if response.opcode != expected or response.status:
                        raise ProtocolError('Unexpected FPGA response')
                    return response
                if retry:
                    break
        raise ProtocolError(f'ACK timeout/retry limit, image={request.image}, sequence={request.sequence}')

    @staticmethod
    def ack_fields(response):
        if len(response.payload) != 16:
            raise ProtocolError('Invalid ACK payload')
        return struct.unpack('<IIII', response.payload)

    def upload(self, image, width, height, pixels, transfer=None):
        validate_image(width, height, pixels)
        if image not in (1, 2):
            raise ValueError('Image must be Golden=1 or Test=2')
        crc = zlib.crc32(pixels)
        request = Packet(BEGIN, image, transfer or secrets.randbelow(0xffffffff) + 1,
                         width=width, height=height, total=len(pixels), image_crc=crc)
        try:
            received, state, _, _ = self.ack_fields(self.exchange(request))
            if received or state != RECEIVING:
                raise ProtocolError('BEGIN did not create an empty receiving image')
            sequence = 1
            for offset in range(0, len(pixels), self.chunk_size):
                payload = pixels[offset:offset + self.chunk_size]
                packet = replace(request, opcode=DATA, sequence=sequence, offset=offset, payload=payload)
                received, state, _, _ = self.ack_fields(self.exchange(packet))
                if received != offset + len(payload) or state != RECEIVING:
                    raise ProtocolError('DATA acknowledgement offset/state mismatch')
                if self.progress:
                    self.progress(image, received, len(pixels))
                sequence += 1
            end = replace(request, opcode=END, sequence=sequence, offset=len(pixels))
            received, state, actual_crc, pair_ready = self.ack_fields(self.exchange(end))
            if received != len(pixels) or state != VALID or actual_crc != crc:
                raise ProtocolError('SDRAM commit CRC/state mismatch')
            readback = bytearray()
            for offset in range(0, len(pixels), self.chunk_size):
                count = min(self.chunk_size, len(pixels) - offset)
                packet = replace(request, opcode=READ, sequence=sequence + 1, offset=offset,
                                 payload=struct.pack('<H', count))
                response = self.exchange(packet)
                if (response.offset != offset or len(response.payload) != count or
                        response.width != width or response.height != height or
                        response.total != len(pixels) or response.image_crc != crc):
                    raise ProtocolError('READ response metadata mismatch')
                if response.payload != pixels[offset:offset + count]:
                    raise ProtocolError(f'SDRAM byte mismatch at image offset {offset}')
                readback.extend(response.payload)
                sequence += 1
            return dict(image=image, transfer_id=request.transfer, width=width, height=height,
                        bytes=len(pixels), crc32=f'{crc:08X}', sdram_crc32=f'{actual_crc:08X}',
                        byte_equal=True, pair_ready=bool(pair_ready), readback=bytes(readback))
        except (ProtocolError, OSError):
            try:
                self.exchange(replace(request, opcode=ABORT))
            except (ProtocolError, OSError):
                pass
            raise
