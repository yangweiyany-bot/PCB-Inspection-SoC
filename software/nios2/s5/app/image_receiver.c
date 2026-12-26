#include <stddef.h>
#include "slot_crc.h"
#include "image_transfer.h"
#include <string.h>

static uint32_t image_base(unsigned image)
{
    return image == 1 ? IMAGE_GOLDEN_BASE : IMAGE_TEST_BASE;
}

int image_range_valid(unsigned image, uint32_t address, uint32_t length)
{
    uint32_t base;
    if (image < 1 || image > 2) return 0;
    base = image_base(image);
    return address >= base && address < base + IMAGE_SLOT_BYTES &&
           length <= base + IMAGE_SLOT_BYTES - address;
}

void image_receiver_init(image_receiver *receiver, const image_memory *memory)
{
    memset(receiver, 0, sizeof(*receiver));
    receiver->memory = *memory;
}

void image_receiver_expire(image_receiver *receiver, uint32_t now)
{
    unsigned i;
    for (i = 0; i < 2; ++i) {
        image_slot *slot = &receiver->slots[i];
        if (slot->state == IMG_RECEIVING &&
            (uint32_t)(now - slot->last_ms) >= IMAGE_TRANSFER_TIMEOUT_MS)
            slot->state = IMG_EMPTY;
    }
}

void image_receiver_error(image_receiver *receiver)
{
    unsigned i;
    for (i = 0; i < 2; ++i)
        if (receiver->slots[i].state == IMG_RECEIVING) receiver->slots[i].state = IMG_EMPTY;
}

int image_receiver_pair(const image_receiver *receiver, image_pair *pair)
{
    if (receiver->slots[0].state != IMG_VALID || receiver->slots[1].state != IMG_VALID) return INS_E_STATE;
    pair->golden.address = IMAGE_GOLDEN_BASE;
    pair->test.address = IMAGE_TEST_BASE;
    pair->golden.width = receiver->slots[0].width;
    pair->golden.height = receiver->slots[0].height;
    pair->test.width = receiver->slots[1].width;
    pair->test.height = receiver->slots[1].height;
    return image_manager_validate(pair);
}

static int metadata_matches(const image_slot *slot, const image_packet *request)
{
    return request->transfer == slot->transfer && request->width == slot->width &&
           request->height == slot->height && request->total == slot->total &&
           request->image_crc == slot->expected_crc;
}

static void put32(uint8_t *p, uint32_t value)
{
    unsigned i;
    for (i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (8 * i));
}

static int compare_bytes(image_receiver *receiver, uint32_t address, const uint8_t *data, unsigned length)
{
    unsigned i;
    uint8_t value;
    for (i = 0; i < length; ++i)
        if (receiver->memory.read(receiver->memory.context, address + i, &value) || value != data[i])
            return -1;
    return 0;
}

static unsigned begin_image(image_receiver *receiver, image_slot *slot, const image_packet *request)
{
    image_pair pair;
    uint32_t total = (uint32_t)request->width * request->height;
    pair.golden.address = IMAGE_GOLDEN_BASE;
    pair.test.address = IMAGE_TEST_BASE;
    pair.golden.width = pair.test.width = request->width;
    pair.golden.height = pair.test.height = request->height;
    if (request->length || request->offset || request->sequence || !request->transfer) return IMG_FORMAT;
    if (image_manager_validate(&pair) != INS_OK || request->total != total) return IMG_SIZE;
    if (!image_range_valid(request->image, image_base(request->image), (total + 1u) & ~1u)) return IMG_RANGE;
    if (slot->transfer == request->transfer) {
        if (metadata_matches(slot, request) && slot->state != IMG_EMPTY) return IMG_OK;
        return IMG_STATE;
    }
    (void)receiver;
    memset(slot, 0, sizeof(*slot));
    slot->transfer = request->transfer;
    slot->width = request->width;
    slot->height = request->height;
    slot->total = total;
    slot->expected_crc = request->image_crc;
    slot->crc = 0xffffffffu;
    slot->next_sequence = 1;
    slot->state = IMG_RECEIVING;
    return IMG_OK;
}

static unsigned receive_data(image_receiver *receiver, image_slot *slot, const image_packet *request)
{
    uint32_t address;
    unsigned i;
    if (!request->length || request->offset > slot->total ||
        request->length > slot->total - request->offset) return IMG_RANGE;
    address = image_base(request->image) + request->offset;
    if (!image_range_valid(request->image, address, request->length)) return IMG_RANGE;
    if (request->sequence + 1u == slot->next_sequence && request->offset == slot->last_offset &&
        request->length == slot->last_length) {
        return compare_bytes(receiver, address, request->payload, request->length) ? IMG_SEQUENCE : IMG_OK;
    }
    if (slot->state != IMG_RECEIVING) return IMG_STATE;
    if (request->sequence != slot->next_sequence || request->offset != slot->received) return IMG_SEQUENCE;
    for (i = 0; i < request->length; ++i) {
        if (receiver->memory.write(receiver->memory.context, address + i, request->payload[i])) {
            slot->state = IMG_EMPTY;
            return IMG_MEMORY;
        }
    }
    if (compare_bytes(receiver, address, request->payload, request->length)) {
        slot->state = IMG_EMPTY;
        return IMG_MEMORY;
    }
    for (i = 0; i < request->length; ++i) slot->crc = image_crc_update(slot->crc, request->payload[i]);
    slot->last_offset = request->offset;
    slot->last_length = request->length;
    slot->received += request->length;
    ++slot->next_sequence;
    return IMG_OK;
}

static unsigned end_image(image_receiver *receiver, image_slot *slot, const image_packet *request)
{
    uint32_t address = image_base(request->image);
    if (request->length || request->offset != slot->total) return IMG_FORMAT;
    if (slot->state == IMG_VALID && request->sequence == slot->next_sequence) return IMG_OK;
    if (slot->state != IMG_RECEIVING) return IMG_STATE;
    if (request->sequence != slot->next_sequence || slot->received != slot->total) return IMG_SEQUENCE;
    if ((slot->crc ^ 0xffffffffu) != slot->expected_crc) {
        slot->state = IMG_EMPTY;
        return IMG_CRC;
    }
    /* The DMA reads a final aligned halfword for odd pixel counts. */
    if ((slot->total & 1u) && receiver->memory.write(receiver->memory.context, address + slot->total, 0)) {
        slot->state = IMG_EMPTY;
        return IMG_MEMORY;
    }
    return image_verify_slot(receiver, request->image);
}

/* The caller owns the upload slot or holds the inspection lock. */
unsigned image_verify_slot(image_receiver *receiver, unsigned image)
{
    image_slot *slot;
    if (image<1 || image>2) return IMG_RANGE;
    slot=&receiver->slots[image-1];
    if (slot_crc(image,image_base(image),slot->total,&slot->verified_crc)) {
        slot->state=IMG_EMPTY;
        return IMG_MEMORY;
    }
    if (slot->verified_crc != slot->expected_crc) {
        slot->state = IMG_EMPTY;
        return IMG_MEMORY;
    }
    slot->state = IMG_VALID;
    return IMG_OK;
}

static unsigned read_image(image_receiver *receiver, image_slot *slot,
                           const image_packet *request, image_packet *response)
{
    unsigned i, count;
    if (slot->state != IMG_VALID) return IMG_STATE;
    if (request->length != 2) return IMG_FORMAT;
    count = request->payload[0] | ((unsigned)request->payload[1] << 8);
    if (!count || count > IMAGE_PACKET_BYTES || request->offset >= slot->total ||
        count > slot->total - request->offset) return IMG_RANGE;
    for (i = 0; i < count; ++i)
        if (receiver->memory.read(receiver->memory.context, image_base(request->image) + request->offset + i,
                                  &response->payload[i])) return IMG_MEMORY;
    response->opcode = IMG_READ_DATA;
    response->length = (uint16_t)count;
    return IMG_OK;
}

void image_receiver_handle(image_receiver *receiver, const image_packet *request,
                           image_packet *response, uint32_t now, int decode_status)
{
    unsigned status = IMG_OK;
    image_slot *slot = 0;
    image_pair pair;
    image_receiver_expire(receiver, now);
    memcpy(response,request,offsetof(image_packet,payload));
    response->opcode = IMG_ACK;
    response->length = 16;
    memset(response->payload, 0, sizeof(response->payload));
    if (request->image >= 1 && request->image <= 2) slot = &receiver->slots[request->image - 1];
    if (decode_status < 0) status = (unsigned)-decode_status;
    else if (!slot) status = IMG_FORMAT;
    else if (receiver->memory.busy(receiver->memory.context)) status = IMG_BUSY;
    else if (request->opcode == IMG_STATUS) {
        if (request->length) status = IMG_FORMAT;
        response->transfer = slot->transfer;
        response->width = slot->width;
        response->height = slot->height;
        response->total = slot->total;
        response->image_crc = slot->expected_crc;
    } else if (request->opcode == IMG_BEGIN) status = begin_image(receiver, slot, request);
    else if (!metadata_matches(slot, request)) status = IMG_STATE;
    else if (request->opcode == IMG_DATA) status = receive_data(receiver, slot, request);
    else if (request->opcode == IMG_END) status = end_image(receiver, slot, request);
    else if (request->opcode == IMG_READ) status = read_image(receiver, slot, request, response);
    else if (request->opcode == IMG_ABORT) {
        if (request->length) status = IMG_FORMAT;
        else slot->state = IMG_EMPTY;
    } else status = IMG_FORMAT;
    if (slot && status == IMG_OK && request->opcode != IMG_STATUS) slot->last_ms = now;
    response->status = (uint8_t)status;
    if (status != IMG_OK) {
        response->opcode = IMG_NACK;
        response->length = 16;
    }
    if (response->opcode != IMG_READ_DATA && slot) {
        put32(response->payload, slot->received);
        put32(response->payload + 4, slot->state);
        put32(response->payload + 8, slot->verified_crc);
        put32(response->payload + 12, image_receiver_pair(receiver, &pair) == INS_OK);
    }
}
