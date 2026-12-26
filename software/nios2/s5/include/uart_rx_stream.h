#ifndef STAGE6A_UART_RX_STREAM_H
#define STAGE6A_UART_RX_STREAM_H
#include "uart_rx_ring.h"
#include "integration_controller.h"
typedef struct {
 uint32_t records,rx_records,roe,fe,pe,brk,toe;
 int decoded;
} stage6a_rx_batch;
void stage6a_stream_gap(integration_controller *controller);
int stage6a_stream_feed(phase3b_uart_rx *,integration_controller *,const phase3b_rx_record *);
void stage6a_stream_batch(phase3b_uart_rx *,integration_controller *,stage6a_rx_batch *);
#endif
