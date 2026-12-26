#ifndef STAGE04_DMA_CONTROL_H
#define STAGE04_DMA_CONTROL_H
#include "hardware_controller.h"
#include "image_pair_dma.h"
#include "image_transfer.h"
enum { ST4_IDLE=0,ST4_RUNNING=1,ST4_PASS=2,ST4_ERROR=3,ST4_TIMEOUT=4 };
typedef struct {
 hardware_controller hw;uint32_t active,result,started_ms,timeout_ms,leading_image;
 uint32_t expected_pixels,expected_high_crc,expected_low_crc;
 uint32_t dma_status,verify_status,pixels,high_crc,low_crc,requests,responses;
} dma_stage4;
void dma_stage4_init(dma_stage4 *,const hardware_controller *);
int dma_stage4_busy(const dma_stage4 *);
int dma_stage4_start(dma_stage4 *,const image_receiver *,unsigned,uint32_t,uint32_t);
void dma_stage4_poll(dma_stage4 *,uint32_t);
#endif
