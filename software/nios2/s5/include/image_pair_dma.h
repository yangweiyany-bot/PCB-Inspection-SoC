#ifndef IMAGE_PAIR_DMA_H
#define IMAGE_PAIR_DMA_H
#include <stdint.h>
struct hardware_controller;
enum { DMA_CONTROL=0,DMA_STATUS=1,DMA_GOLDEN=2,DMA_TEST=3,DMA_WIDTH=4,
       DMA_HEIGHT=5,DMA_TIMEOUT=6,DMA_PIXELS=7,DMA_REQUESTS=8,DMA_RESPONSES=9,DMA_FIFO=10 };
enum { DMA_BUSY=1,DMA_DONE=2,DMA_ERROR=4,DMA_ABORTED=8,DMA_PENDING=16,
       DMA_RESETTING=32,DMA_TIMED_OUT=64 };
typedef struct { uint32_t golden,test,width,height,timeout; } dma_config;
uint32_t image_dma_status(const struct hardware_controller *hw);
int image_dma_reset_idle(const struct hardware_controller *hw);
int image_dma_configure(const struct hardware_controller *hw,const dma_config *config);
int image_dma_start(const struct hardware_controller *hw);
void image_dma_abort(const struct hardware_controller *hw);
#endif
