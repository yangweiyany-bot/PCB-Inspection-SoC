#ifndef IMAGE_TRANSFER_H
#define IMAGE_TRANSFER_H
#include "largeframe_profile.h"

#include <stdint.h>
#include "image_manager.h"

#define IMAGE_PACKET_BYTES 256u
#define IMAGE_HEADER_BYTES 36u
#define IMAGE_RAW_BYTES (IMAGE_HEADER_BYTES + IMAGE_PACKET_BYTES + 4u)
#define IMAGE_SLOT_BYTES 409600u
#define IMAGE_GOLDEN_BASE 0x01000000u
#define IMAGE_TEST_BASE 0x01100000u
#define IMAGE_TRANSFER_TIMEOUT_MS 30000u
#define IMAGE_FRAME_TIMEOUT_MS 2000u

enum image_opcode { IMG_BEGIN=1, IMG_DATA, IMG_END, IMG_STATUS, IMG_READ, IMG_ABORT,
                    IMG_ACK=128, IMG_NACK, IMG_READ_DATA };
enum image_status { IMG_OK, IMG_VERSION, IMG_FORMAT, IMG_CRC, IMG_SEQUENCE,
                    IMG_STATE, IMG_SIZE, IMG_RANGE, IMG_MEMORY, IMG_TIMEOUT, IMG_BUSY };
enum image_state { IMG_EMPTY, IMG_RECEIVING, IMG_VALID };

#include "pcb8_protocol.h"
typedef pcb8_packet image_packet;
typedef pcb8_decoder image_decoder;
#define image_crc_update pcb8_crc_update
#define image_decoder_init pcb8_decoder_init
#define image_decode_byte pcb8_decode_byte
#define image_encode pcb8_encode
typedef struct {
    void *context;
    int (*write)(void *context, uint32_t address, uint8_t value);
    int (*read)(void *context, uint32_t address, uint8_t *value);
    int (*busy)(void *context);
} image_memory;

typedef struct {
    uint32_t transfer, total, expected_crc, received, crc, verified_crc;
    uint32_t next_sequence, last_offset, last_length, last_ms;
    uint16_t width, height;
    uint8_t state;
} image_slot;

typedef struct image_receiver {
    image_memory memory;
    image_slot slots[2];
} image_receiver;

typedef int (*image_emit)(void *context, uint8_t byte);

uint32_t image_crc_update(uint32_t crc, uint8_t byte);
uint32_t image_crc(const uint8_t *bytes, unsigned length);
void image_decoder_init(image_decoder *decoder);
/* Returns 1 for a CRC-valid packet, negative status for a rejected packet, else 0. */
int image_decode_byte(image_decoder *decoder, uint8_t byte, uint32_t now, image_packet *packet);
int image_encode(const image_packet *packet, image_emit emit, void *context);
void image_receiver_init(image_receiver *receiver, const image_memory *memory);
void image_receiver_expire(image_receiver *receiver, uint32_t now);
void image_receiver_error(image_receiver *receiver);
void image_receiver_handle(image_receiver *receiver, const image_packet *request,
                           image_packet *response, uint32_t now, int decode_status);
unsigned image_verify_slot(image_receiver *,unsigned);
int image_receiver_pair(const image_receiver *receiver, image_pair *pair);
int image_range_valid(unsigned image, uint32_t address, uint32_t length);

#endif
