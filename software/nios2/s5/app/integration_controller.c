#include "integration_controller.h"
#include "inspection_report.h"
#include "image_pair_dma.h"
#include "image_stage5.h"
#include <string.h>

static uint16_t ig_get16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t ig_get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void ig_put32(uint8_t *p, uint32_t value)
{
    unsigned i;
    for (i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (i * 8));
}

static int ig_busy(void *context)
{
    integration_controller *c = context;
    return c->locked || image_stage5_busy(c->hardware.processing) || (c->io.busy_external && c->io.busy_external(c->io.context));
}

static int ig_read(void *context, uint32_t address, uint8_t *value)
{
    integration_controller *c = context;
    return c->io.read_byte(c->io.context, address, value);
}

static int ig_write(void *context, uint32_t address, uint8_t value)
{
    integration_controller *c = context;
    return c->io.write_byte(c->io.context, address, value);
}

void integration_init(integration_controller *c, const integration_io *io,
                      char *report_buffer, uint32_t report_capacity)
{
    image_memory memory;
    memset(c, 0, sizeof(*c));
    c->io = *io;
    c->report_buffer = report_buffer;
    c->report_capacity = report_capacity;
    c->hardware.context = io->context;
    c->hardware.read = io->read_mm;
    c->hardware.write = io->write_mm;
    c->hardware.ticks = io->ticks;
    c->hardware.tick_hz = io->hz;
    hardware_controller_init(&c->hardware);
    c->hardware.service_uart = io->pump_uart;
    image_manager_init(&c->images);
    task_manager_init(&c->manager, &c->hardware, &c->images);
    memory.context = c;
    memory.read = ig_read;
    memory.write = ig_write;
    memory.busy = ig_busy;
    image_receiver_init(&c->receiver, &memory);
    image_decoder_init(&c->decoder);
    c->hardware.processing=io->processing;
    c->hardware.receiver=&c->receiver;
    image_stage5_init(io->processing,&c->hardware);
}

static unsigned ig_begin(integration_controller *c, const image_packet *p)
{
    inspection_config config;
    image_pair pair;
    uint32_t id, requested, milliseconds, hz;
    const uint8_t *data = p->payload;
    unsigned i;
    int rc;
    if (p->length != INSPECT_REQUEST_BYTES || p->image || p->offset ||
        p->width || p->height || p->total || p->image_crc) return IMG_FORMAT;
    /* Zero retains the v1 coverage contract. Nonzero modes are fingerprinted. */
    uint16_t options = ig_get16(data + 34);
    if (options && (!c->negotiated || options < 0xb001u || options > 0xb003u)) return IMG_FORMAT;
    requested = ig_get32(data);
    if (!requested || requested != p->transfer) return IMG_FORMAT;
    if (requested == c->request_id)
        return memcmp(c->fingerprint, data, INSPECT_REQUEST_BYTES) ? IMG_STATE : IMG_OK;
    if (requested < c->request_id) return IMG_STATE;
    if (ig_busy(c) || c->manager.state != INS_IDLE) return IMG_BUSY;
    if (image_receiver_pair(&c->receiver, &pair) != INS_OK) return IMG_STATE;
    for (i = 0; i < 2; ++i) {
        const image_slot *slot = &c->receiver.slots[i];
        if (ig_get32(data + 4 + i * 4) != slot->transfer) return IMG_STATE;
        if (ig_get32(data + 12 + i * 4) != slot->verified_crc) return IMG_CRC;
        if (!(options & 1u) && c->read_coverage[i] != slot->total) return IMG_STATE;
    }
    /* A new task always consumes a new Test. Reuse must be explicit. */
    if (c->generation[1] == c->consumed[1] ||
        ((c->generation[0] == c->consumed[0]) != !!(options & 2u))) return IMG_STATE;
    if ((options & 2u) && (!c->report_acknowledged ||
        ig_get32(c->fingerprint+4) != c->receiver.slots[0].transfer)) return IMG_STATE;
    memset(&config, 0, sizeof(config));
    config.images = pair;
    config.threshold = ig_get16(data + 20);
    config.morphology = (morphology_mode)data[22];
    config.policy.enabled = data[23];
    milliseconds = ig_get32(data + 24);
    config.policy.min_area = ig_get16(data + 28);
    config.policy.max_area = ig_get16(data + 30);
    config.policy.allowed_count = ig_get16(data + 32);
    hz = c->io.hz(c->io.context);
    if (hz != 1000 || !milliseconds || milliseconds > 0x7fffffffu || config.threshold != 32 ||
        data[22] != 1 || data[23] > 1 ||
        (config.policy.enabled && (!config.policy.min_area ||
        (config.policy.max_area && config.policy.max_area < config.policy.min_area) ||
        config.policy.allowed_count > INSPECTION_MAX_DEFECTS))) return IMG_FORMAT;
    config.timeout_ticks = milliseconds;
    c->locked = 1;
    c->scan_ms=0;
    if (options & 2u) {
        uint32_t start=c->io.ticks(c->io.context);
        unsigned verified=image_verify_slot(&c->receiver,1);
        c->scan_ms=c->io.ticks(c->io.context)-start;
        if (verified != IMG_OK) {
            c->receiver.slots[0].state=IMG_EMPTY;
            c->locked=0;
            return verified;
        }
    }
    rc = task_manager_create(&c->manager, &id);
    if (rc) { c->locked = 0; return IMG_BUSY; }
    c->retired=0;
    c->request_id = requested;
    memcpy(c->fingerprint, data, INSPECT_REQUEST_BYTES);
    c->consumed[0] = c->generation[0];
    c->consumed[1] = c->generation[1];
    c->report_size = c->report_served = c->jtag_position = 0;
    c->report_ready = c->report_acknowledged = c->report_error = 0;
    rc = task_manager_configure(&c->manager, &config);
    if (!rc) rc = task_manager_start(&c->manager);
    if (rc && c->manager.state == INS_CONFIGURING) task_manager_cancel(&c->manager);
    return IMG_OK; /* An accepted hardware failure is delivered as a terminal task report. */
}

static void ig_snapshot(integration_controller *c, image_packet *response)
{
    uint8_t *p = response->payload;
    response->length = INSPECT_RESPONSE_BYTES;
    ig_put32(p, c->request_id);
    ig_put32(p + 4, c->retired ? 0 : c->manager.report.task_id);
    ig_put32(p + 8, c->request_id && !c->retired ? (uint32_t)c->manager.report.status : INS_IDLE);
    ig_put32(p + 12, c->manager.report.cleanup_pending);
    ig_put32(p + 16, c->report_size);
    ig_put32(p + 20, c->report_crc);
    ig_put32(p + 24, (uint32_t)c->locked | ((uint32_t)c->report_ready << 1) |
                         ((uint32_t)c->report_acknowledged << 2) | ((uint32_t)c->report_error << 3) |
                         (c->negotiated ? 0x53360700u : 0u));
    ig_put32(p + 28, 0);
}

static unsigned ig_control(integration_controller *c, const image_packet *p, image_packet *response)
{
    uint32_t count;
    if (p->image) return IMG_FORMAT;
    if (p->opcode == INSPECT_STATS) {
        uint32_t stats[12]={0};
        if (!c->negotiated || p->length || !c->io.rx_stats || p->transfer!=c->request_id)
            return IMG_STATE;
        c->io.rx_stats(stats);
        stats[11]=c->scan_ms;
        response->length=sizeof(stats);
        for(count=0;count<12;count++) ig_put32(response->payload+count*4,stats[count]);
        return IMG_OK;
    }
    if (p->opcode == LF_CAPABILITIES) {
        static const uint32_t values[8]={LF_HARDWARE_ID,1u,LF_MAX_DIM,LF_MAX_DIM,IMAGE_SLOT_BYTES,65536u,512u,256u};
        if(p->image||p->transfer||p->sequence||p->width||p->height||p->offset||p->total||p->image_crc||p->length)return IMG_FORMAT;
        if(c->hardware.read(c->hardware.context,HW_DMA_BASE+44u)!=LF_HARDWARE_ID || c->hardware.read(c->hardware.context,HW_DMA_BASE+48u)!=LF_MAX_DIM)return IMG_STATE;
        response->length=32u;
        for(count=0;count<8;count++)ig_put32(response->payload+4*count,values[count]);
        return IMG_OK;
    }
    if (p->opcode == INSPECT_BEGIN) return ig_begin(c, p);
    if (p->opcode == INSPECT_STATUS) {
        if (p->length) return IMG_FORMAT;
        if (!p->transfer) c->negotiated = (p->sequence == 0x53360001u);
        return p->transfer && (c->retired || p->transfer != c->request_id) ? IMG_STATE : IMG_OK;
    }
    if (!c->request_id || p->transfer != c->request_id || !c->report_ready) return IMG_STATE;
    if (p->opcode == INSPECT_REPORT_READ) {
        if (p->length != 2) return IMG_FORMAT;
        count = ig_get16(p->payload);
        if (!count || count > IMAGE_PACKET_BYTES || p->offset >= c->report_size ||
            count > c->report_size - p->offset) return IMG_RANGE;
        response->opcode = IMG_READ_DATA;
        response->length = (uint16_t)count;
        response->total = c->report_size;
        response->image_crc = c->report_crc;
        memcpy(response->payload, c->report_buffer + p->offset, count);
        if (p->offset <= c->report_served && p->offset + count > c->report_served)
            c->report_served = p->offset + count;
        return IMG_OK;
    }
    if (p->opcode == INSPECT_REPORT_ACK) {
        if (p->length != 4 || ig_get32(p->payload) != c->report_crc) return IMG_CRC;
        if (c->report_served != c->report_size) return IMG_SEQUENCE;
        if (c->manager.report.cleanup_pending) return IMG_BUSY;
        if (c->locked && task_manager_finish(&c->manager) != INS_OK) return IMG_BUSY;
        c->report_acknowledged = 1;
        c->locked = 0;
        return IMG_OK;
    }
    return IMG_FORMAT;
}

static int ig_encode_byte(void *context, uint8_t byte)
{
    integration_controller *c = context;
    if (c->tx_size == INSPECT_TX_CAPACITY) return -1;
    c->tx[c->tx_size++] = byte;
    return 0;
}

static void ig_process(integration_controller *c)
{
    image_packet *p = &c->request, *r = &c->response;
    uint32_t now = c->io.ticks(c->io.context);
    unsigned status;
    int decoded = c->packet_ready;
    c->packet_ready = 0;
    if (c->local) {
        *r=*p; r->opcode=IMG_NACK; r->status=IMG_BUSY; r->length=0;
    } else if (p->opcode >= INSPECT_BEGIN && p->opcode <= INSPECT_STATS) {
        *r = *p;
        r->opcode = IMG_ACK;
        status = decoded < 0 ? (unsigned)-decoded : ig_control(c, p, r);
        r->status = (uint8_t)status;
        if (status) r->opcode = IMG_NACK;
        if (r->opcode != IMG_READ_DATA && ((p->opcode!=LF_CAPABILITIES && p->opcode!=INSPECT_STATS) || status)) ig_snapshot(c, r);
    } else {
        uint32_t previous = 0;
        unsigned slot = p->image - 1u;
        if (slot < 2) previous = c->receiver.slots[slot].transfer;
        image_receiver_handle(&c->receiver, p, r, now, decoded);
        if (slot < 2 && r->opcode == IMG_ACK && p->opcode == IMG_BEGIN && previous != p->transfer) {
            ++c->generation[slot];
            c->read_coverage[slot] = 0;
        }
        if (slot < 2 && r->opcode == IMG_READ_DATA && p->offset <= c->read_coverage[slot] &&
            p->offset + r->length > c->read_coverage[slot]) c->read_coverage[slot] = p->offset + r->length;
    }
    c->tx_size = c->tx_position = 0;
    if (image_encode(r, ig_encode_byte, c)) c->report_error = 1;
    if(c->io.response_observed)c->io.response_observed(c->io.context,r->opcode);
}

void integration_receive(integration_controller *c, uint8_t byte)
{
    int decoded = image_decode_byte(&c->decoder, byte, c->io.ticks(c->io.context), &c->request);
    if (decoded) c->packet_ready = decoded;
}

void integration_uart_error(integration_controller *c)
{
    image_decoder_init(&c->decoder);
    c->packet_ready = 0;
    image_receiver_error(&c->receiver);
}

static int ig_report_write(void *context, const char *data, unsigned length)
{
    integration_controller *c = context;
    unsigned i;
    if (!length) { if(c->io.pump_uart)c->io.pump_uart(c->io.context); return 0; }
    if (length > c->report_capacity - c->report_size) return -1;
    for (i = 0; i < length; ++i) {
        c->report_buffer[c->report_size++] = data[i];
        c->report_crc = image_crc_update(c->report_crc, (uint8_t)data[i]);
        if (c->io.pump_uart && (c->report_size & 3u) == 0) c->io.pump_uart(c->io.context);
    }
    return 0;
}

void integration_poll(integration_controller *c)
{
    image_stage5_poll(c->hardware.processing,c->io.ticks(c->io.context));
    if (c->packet_ready && c->tx_size == c->tx_position) ig_process(c);
    image_receiver_expire(&c->receiver, c->io.ticks(c->io.context));
    if (!c->locked || c->local) return;
    task_manager_poll(&c->manager);
    if (!c->report_ready && !c->serializing && !c->report_error &&
        c->manager.state >= INS_SUCCESS && !c->manager.report.cleanup_pending) {
        c->serializing = 1;
        c->report_crc = 0xffffffffu;
        c->report_size = 0;
        if (inspection_report_json(&c->manager.report, ig_report_write, c)) c->report_error = 1;
        else {
            c->report_crc ^= 0xffffffffu;
            c->report_ready = 1;
        }
        c->serializing = 0;
    }
}

int integration_tx_byte(const integration_controller *c)
{
    return c->tx_position < c->tx_size ? c->tx[c->tx_position] : -1;
}

void integration_tx_consume(integration_controller *c)
{
    if (c->tx_position < c->tx_size) ++c->tx_position;
}
