#ifndef IMAGE_STAGE5_H
#define IMAGE_STAGE5_H
#include "dma_stage4.h"
#define ST5_CAPACITY 256u
enum { ST5_IDLE,ST5_RUNNING,ST5_SUCCESS,ST5_ERROR,ST5_TIMEOUT,ST5_OVERFLOW };
enum { ST5_E_NONE,ST5_E_DMA,ST5_E_PROTOCOL,ST5_E_OVERFLOW,ST5_E_RESULT,ST5_E_TIMEOUT };
typedef struct { uint32_t threshold,morphology,timeout_ms,policy_enabled,min_area,max_area; } stage5_config;
/* Original-image inclusive coordinates (raw CCL crop coordinates plus three). */
typedef struct { uint16_t label,x_min,y_min,x_max,y_max; uint32_t area; } stage5_candidate;
typedef struct image_stage5 {
 hardware_controller hw;stage5_config config;
 uint32_t active,result,valid,error_code,started_ms,expected_pixels,cropped_pixels,width,height;
 uint32_t count,qualifying_count,dma_status,dt_status,morph_status,ccl_status;
 uint32_t dma_pixels,dt_pixels,morph_pixels,ccl_pixels,requests,responses,region_count,abort_sent;
 stage5_candidate candidates[ST5_CAPACITY];
} image_stage5;
void image_stage5_init(image_stage5 *,const hardware_controller *);
int image_stage5_busy(const image_stage5 *);
int image_stage5_start(image_stage5 *,const image_receiver *,const stage5_config *,uint32_t);
void image_stage5_poll(image_stage5 *,uint32_t);
const stage5_candidate *image_stage5_get(const image_stage5 *,unsigned);
#endif
