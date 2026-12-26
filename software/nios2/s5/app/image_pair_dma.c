/* Register sequence extracted from the original V0.6 detect() controller. */
#include "hardware_controller.h"
#include "image_pair_dma.h"
#define DMA_BASE_ADDRESS HW_DMA_BASE
#define MEMORY_BASE SDRAM_BEGIN
#define MEMORY_SPAN (SDRAM_END-SDRAM_BEGIN)
uint32_t image_dma_status(const hardware_controller *hw) {return hardware_read(hw,DMA_BASE_ADDRESS,DMA_STATUS);}
int image_dma_reset_idle(const hardware_controller *hw)
{
    unsigned poll;
    if(image_dma_status(hw)&(DMA_BUSY|DMA_PENDING)) return -1;
    hardware_write(hw,DMA_BASE_ADDRESS,DMA_CONTROL,16);
    for(poll=0;poll<10000;++poll) if(!(image_dma_status(hw)&DMA_RESETTING)) return 0;
    return -1;
}
int image_dma_configure(const hardware_controller *hw,const dma_config *config)
{
    uint32_t bytes;
    if(!config || config->width<7 || config->width>LF_MAX_DIM || config->height<7 || config->height>LF_MAX_DIM) return -1;
    bytes=(config->width*config->height+1u)&~1u;
    if((config->golden&1u) || (config->test&1u) ||
       config->golden<MEMORY_BASE || config->golden>=MEMORY_BASE+MEMORY_SPAN ||
       config->test<MEMORY_BASE || config->test>=MEMORY_BASE+MEMORY_SPAN ||
       bytes>MEMORY_BASE+MEMORY_SPAN-config->golden || bytes>MEMORY_BASE+MEMORY_SPAN-config->test ||
       (config->golden<config->test+bytes && config->test<config->golden+bytes)) return -1;
    if(image_dma_status(hw)&(DMA_BUSY|DMA_PENDING|DMA_RESETTING)) return -1;
    hardware_write(hw,DMA_BASE_ADDRESS,DMA_CONTROL,4);
    hardware_write(hw,DMA_BASE_ADDRESS,DMA_GOLDEN,config->golden);hardware_write(hw,DMA_BASE_ADDRESS,DMA_TEST,config->test);
    hardware_write(hw,DMA_BASE_ADDRESS,DMA_WIDTH,config->width);hardware_write(hw,DMA_BASE_ADDRESS,DMA_HEIGHT,config->height);
    hardware_write(hw,DMA_BASE_ADDRESS,DMA_TIMEOUT,config->timeout);
    return (image_dma_status(hw)&DMA_ERROR)?-1:0;
}
int image_dma_start(const hardware_controller *hw)
{
    if(image_dma_status(hw)&(DMA_BUSY|DMA_PENDING|DMA_RESETTING|DMA_ERROR)) return -1;
    hardware_write(hw,DMA_BASE_ADDRESS,DMA_CONTROL,1);
    return (image_dma_status(hw)&DMA_ERROR)?-1:0;
}
void image_dma_abort(const hardware_controller *hw) {hardware_write(hw,DMA_BASE_ADDRESS,DMA_CONTROL,2);}
