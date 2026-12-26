#ifndef STAGE5_DEBUG_H
#define STAGE5_DEBUG_H
#include <stdint.h>
/* Internal RAM mailbox v5. No new PCB8 opcodes; request written last. */
typedef struct {
 uint32_t schema,request_id,processed_id,threshold,morphology,timeout_ms,policy_enabled,min_area,max_area;
 uint32_t result,active,valid,count,qualifying_count,dma_status,dt_status,morph_status,ccl_status;
 uint32_t dma_pixels,dt_pixels,morph_pixels,ccl_pixels,requests,responses,region_count;
 uint32_t candidate_address,candidate_stride,candidate_capacity,error_code;
} stage5_debug;
extern volatile stage5_debug g_stage05_mailbox;
#endif
