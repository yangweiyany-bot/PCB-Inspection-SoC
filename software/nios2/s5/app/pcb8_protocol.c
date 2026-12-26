/* Audited PCB8 V1 frame layer; namespace-only port of legacy image_protocol.c. */
#include "pcb8_protocol.h"
#include <string.h>

static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void put16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void put32(uint8_t *p, uint32_t value)
{
    unsigned i;
    for (i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (i * 8));
}

uint32_t pcb8_crc_update(uint32_t crc, uint8_t byte)
{
    /* Reflected CRC32. Four recurrence steps per table entry. */
    static const uint32_t nibble[16] = {
        0x00000000u, 0x1db71064u, 0x3b6e20c8u, 0x26d930acu,
        0x76dc4190u, 0x6b6b51f4u, 0x4db26158u, 0x5005713cu,
        0xedb88320u, 0xf00f9344u, 0xd6d6a3e8u, 0xcb61b38cu,
        0x9b64c2b0u, 0x86d3d2d4u, 0xa00ae278u, 0xbdbdf21cu,
    };
    crc ^= byte;
    crc = (crc >> 4) ^ nibble[crc & 15u];
    return (crc >> 4) ^ nibble[crc & 15u];
}

uint32_t pcb8_crc(const uint8_t *bytes, unsigned length)
{
    uint32_t crc = 0xffffffffu;
    unsigned i;
    for (i = 0; i < length; ++i) crc = pcb8_crc_update(crc, bytes[i]);
    return crc ^ 0xffffffffu;
}

void pcb8_decoder_init(pcb8_decoder *decoder)
{
    memset(decoder, 0, sizeof(*decoder));
}

static int decode_packet(const uint8_t *raw, unsigned length, pcb8_packet *packet)
{
    if (length < PCB8_HEADER_BYTES + 4u || memcmp(raw, "PCB8", 4)) return 0;
    memset(packet, 0, sizeof(*packet));
    packet->opcode = raw[5];
    packet->image = raw[6];
    packet->status = raw[7];
    packet->transfer = get32(raw + 8);
    packet->sequence = get32(raw + 12);
    packet->width = get16(raw + 16);
    packet->height = get16(raw + 18);
    packet->length = get16(raw + 20);
    packet->offset = get32(raw + 24);
    packet->total = get32(raw + 28);
    packet->image_crc = get32(raw + 32);
    if (raw[4] != 1) return -PCB8_VERSION;
    if (get16(raw + 22) || packet->status || packet->length > PCB8_PACKET_BYTES ||
        length != PCB8_HEADER_BYTES + packet->length + 4u) return -PCB8_FORMAT;
    if (pcb8_crc(raw, length - 4u) != get32(raw + length - 4u)) return -PCB8_CRC;
    memcpy(packet->payload, raw + PCB8_HEADER_BYTES, packet->length);
    return 1;
}

int pcb8_decode_byte(pcb8_decoder *decoder, uint8_t byte, uint32_t now, pcb8_packet *packet)
{
    int result = 0;
    if (decoder->active && (uint32_t)(now - decoder->last_ms) >= PCB8_FRAME_TIMEOUT_MS)
        pcb8_decoder_init(decoder);
    decoder->last_ms = now;
    if (byte == 0x7e) {
        if (decoder->active && decoder->used && !decoder->dropping && !decoder->escaped)
            result = decode_packet(decoder->bytes, decoder->used, packet);
        decoder->active = 1;
        decoder->used = 0;
        decoder->escaped = 0;
        decoder->dropping = 0;
        return result;
    }
    if (!decoder->active || decoder->dropping) return 0;
    if (decoder->escaped) {
        byte ^= 0x20;
        decoder->escaped = 0;
    } else if (byte == 0x7d) {
        decoder->escaped = 1;
        return 0;
    }
    if (decoder->used == PCB8_RAW_BYTES) decoder->dropping = 1;
    else decoder->bytes[decoder->used++] = byte;
    return 0;
}

static int emit_escaped(pcb8_emit emit, void *context, uint8_t byte)
{
    if (byte == 0x7e || byte == 0x7d) {
        if (emit(context, 0x7d)) return -1;
        byte ^= 0x20;
    }
    return emit(context, byte);
}

int pcb8_encode(const pcb8_packet *packet, pcb8_emit emit, void *context)
{
    uint8_t header[PCB8_HEADER_BYTES];
    uint32_t crc = 0xffffffffu;
    unsigned i;
    if (packet->length > PCB8_PACKET_BYTES) return -1;
    memset(header, 0, sizeof(header));
    memcpy(header, "PCB8", 4);
    header[4] = 1;
    header[5] = packet->opcode;
    header[6] = packet->image;
    header[7] = packet->status;
    put32(header + 8, packet->transfer);
    put32(header + 12, packet->sequence);
    put16(header + 16, packet->width);
    put16(header + 18, packet->height);
    put16(header + 20, packet->length);
    put32(header + 24, packet->offset);
    put32(header + 28, packet->total);
    put32(header + 32, packet->image_crc);
    if (emit(context, 0x7e)) return -1;
    for (i = 0; i < PCB8_HEADER_BYTES; ++i) {
        crc = pcb8_crc_update(crc, header[i]);
        if (emit_escaped(emit, context, header[i])) return -1;
    }
    for (i = 0; i < packet->length; ++i) {
        crc = pcb8_crc_update(crc, packet->payload[i]);
        if (emit_escaped(emit, context, packet->payload[i])) return -1;
    }
    crc ^= 0xffffffffu;
    for (i = 0; i < 4; ++i)
        if (emit_escaped(emit, context, (uint8_t)(crc >> (i * 8)))) return -1;
    return emit(context, 0x7e);
}
