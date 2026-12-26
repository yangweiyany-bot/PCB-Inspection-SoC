#ifndef STAGE4_DEBUG_H
#define STAGE4_DEBUG_H
#include <stdint.h>
/* Write leading_image/timeout first, then a NEW nonzero request_id last.
 * request_id=0 at boot: no automatic DMA, no new PCB8 opcode. */
typedef struct {
 uint32_t schema,request_id,leading_image,timeout_ms,processed_id,result,active;
 uint32_t dma_status,verify_status,pixels,high_crc,low_crc,requests,responses;
} stage4_debug;
extern volatile stage4_debug g_stage04_mailbox;
#endif
