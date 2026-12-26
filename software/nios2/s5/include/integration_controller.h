#ifndef INTEGRATION_CONTROLLER_H
#define INTEGRATION_CONTROLLER_H

#include "image_transfer.h"
#include "task_manager.h"

#define INSPECT_STATS 21u
#define INSPECT_BEGIN 16u
#define INSPECT_STATUS 17u
#define INSPECT_REPORT_READ 18u
#define INSPECT_REPORT_ACK 19u
#define INSPECT_REQUEST_BYTES 36u
#define INSPECT_RESPONSE_BYTES 32u
#define INSPECT_REPORT_BASE 0x01204000u
#define INSPECT_REPORT_CAPACITY 65536u
#define INSPECT_TX_CAPACITY (2u * IMAGE_RAW_BYTES + 2u)

typedef struct {
    void *context;
    uint32_t (*read_mm)(void *, uint32_t);
    void (*write_mm)(void *, uint32_t, uint32_t);
    int (*read_byte)(void *, uint32_t, uint8_t *);
    int (*write_byte)(void *, uint32_t, uint8_t);
    uint32_t (*ticks)(void *);
    uint32_t (*hz)(void *);
    void (*pump_uart)(void *);
    struct image_stage5 *processing;
    void (*response_observed)(void *,unsigned);
    void (*rx_stats)(uint32_t *);
    int (*busy_external)(void *);
} integration_io;

typedef struct {
    task_manager manager;
    image_manager images;
    hardware_controller hardware;
    image_receiver receiver;
    image_decoder decoder;
    image_packet request, response;
    integration_io io;
    uint8_t tx[INSPECT_TX_CAPACITY];
    unsigned tx_size, tx_position;
    int packet_ready;
    uint8_t fingerprint[INSPECT_REQUEST_BYTES];
    uint32_t request_id, generation[2], consumed[2], read_coverage[2];
    uint32_t scan_ms;
    uint32_t report_size, report_crc, report_served, jtag_position;
    char *report_buffer;
    uint32_t report_capacity;
    uint8_t negotiated, local, retired;
    uint8_t locked, report_ready, report_acknowledged, serializing, report_error;
} integration_controller;

void integration_init(integration_controller *controller, const integration_io *io,
                      char *report_buffer, uint32_t report_capacity);
void integration_receive(integration_controller *controller, uint8_t byte);
void integration_poll(integration_controller *controller);
void integration_uart_error(integration_controller *controller);
/* These helpers expose one pending encoded response to the nonblocking UART driver. */
int integration_tx_byte(const integration_controller *controller);
void integration_tx_consume(integration_controller *controller);

#endif
