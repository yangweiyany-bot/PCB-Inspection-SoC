#ifndef STAGE06_HARDWARE_CONTROLLER_H
#define STAGE06_HARDWARE_CONTROLLER_H
#include "image_manager.h"
#ifdef STAGE04_HOST
#define HW_DMA_BASE 0x8100u
#else
#include "system.h"
#define HW_DMA_BASE DMA_BASE
#endif
#define HW_ROUTE_BASE 0x8160u
#define HW_DT_BASE 0x8180u
#define HW_MORPH_BASE 0x81a0u
#define HW_CCL_BASE 0x81c0u
#define HW_BUSY 0x100u
enum { HW_IDLE,HW_RUNNING,HW_SUCCESS,HW_INVALID,HW_OVERFLOW,HW_DMA_ERROR };
struct image_stage5;struct image_receiver;
typedef struct hardware_controller {
 void *context;uint32_t (*read)(void *,uint32_t);void (*write)(void *,uint32_t,uint32_t);
 uint32_t (*ticks)(void *);uint32_t (*tick_hz)(void *);uint8_t cleanup_active;
 void (*service_uart)(void *);struct image_stage5 *processing;const struct image_receiver *receiver;
 uint32_t threshold,morphology,timeout_ms,policy_enabled,min_area,max_area;
} hardware_controller;
typedef struct { uint32_t status,id,flags; } hardware_snapshot;
uint32_t hardware_read(const hardware_controller *,uint32_t,unsigned);
void hardware_write(const hardware_controller *,uint32_t,unsigned,uint32_t);
void hardware_controller_init(hardware_controller *);
hardware_snapshot hardware_status(hardware_controller *);
int hardware_configure(hardware_controller *,const inspection_config *);
int hardware_start(hardware_controller *,uint32_t *);
void hardware_cancel(hardware_controller *);
#endif
