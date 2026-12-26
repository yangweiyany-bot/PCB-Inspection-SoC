#ifndef STAGE03_H
#define STAGE03_H
#include "image_transfer.h"
typedef struct { image_receiver receiver; pcb8_decoder decoder; pcb8_packet request,response; } stage03_controller;
void stage03_init(stage03_controller *, const image_memory *);
int stage03_feed(stage03_controller *, uint8_t, uint32_t);
void stage03_uart_error(stage03_controller *);
int stage03_sdram_read(void *,uint32_t,uint8_t *);
int stage03_sdram_write(void *,uint32_t,uint8_t);
#endif
