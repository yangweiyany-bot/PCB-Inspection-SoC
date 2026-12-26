#ifndef PCB8_PROTOCOL_H
#define PCB8_PROTOCOL_H
#include <stdint.h>
#define PCB8_PACKET_BYTES 256u
#define PCB8_HEADER_BYTES 36u
#define PCB8_RAW_BYTES (PCB8_HEADER_BYTES + PCB8_PACKET_BYTES + 4u)
#define PCB8_WIRE_BYTES (2u * PCB8_RAW_BYTES + 2u)
#define PCB8_FRAME_TIMEOUT_MS 2000u
enum pcb8_opcode { PCB8_INSPECT_STATUS=17, PCB8_ACK=128, PCB8_NACK=129 };
enum pcb8_status { PCB8_OK, PCB8_VERSION, PCB8_FORMAT, PCB8_CRC,
 PCB8_SEQUENCE, PCB8_STATE, PCB8_SIZE, PCB8_RANGE, PCB8_MEMORY, PCB8_TIMEOUT, PCB8_BUSY };
typedef struct {
 uint8_t opcode, image, status;
 uint32_t transfer, sequence;
 uint16_t width, height, length;
 uint32_t offset, total, image_crc;
 uint8_t payload[PCB8_PACKET_BYTES];
} pcb8_packet;
typedef struct {
 uint8_t bytes[PCB8_RAW_BYTES];
 unsigned used;
 uint8_t active, escaped, dropping;
 uint32_t last_ms;
} pcb8_decoder;
typedef int (*pcb8_emit)(void *, uint8_t);
uint32_t pcb8_crc_update(uint32_t crc, uint8_t byte);
uint32_t pcb8_crc(const uint8_t *bytes, unsigned length);
void pcb8_decoder_init(pcb8_decoder *decoder);
/* 1: valid; negative status: identified rejected request; 0: incomplete/drop. */
int pcb8_decode_byte(pcb8_decoder *, uint8_t, uint32_t now_ms, pcb8_packet *);
int pcb8_encode(const pcb8_packet *, pcb8_emit, void *);
/* Idle STATUS only. Other business commands deliberately have no response. */
int pcb8_handle_status(const pcb8_packet *, int decode_status, pcb8_packet *);
#endif
