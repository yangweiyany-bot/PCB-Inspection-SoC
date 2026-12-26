/* Real Nios MMIO backend. Mock memory exists ONLY in offline test code. */
#include "stage03.h"
#include "system.h"
#include "io.h"
#if SDRAM_BASE != 0x01000000 || SDRAM_SPAN != 16777216 || ALT_CPU_DCACHE_SIZE != 0
#error Stage03_SDRAM_map_or_cache_mismatch
#endif
static int allowed(uint32_t a) {
 return image_range_valid(1,a,1)||image_range_valid(2,a,1);
}
int stage03_sdram_read(void *ctx,uint32_t a,uint8_t *v) {
 (void)ctx;if(!allowed(a))return -1;*v=IORD_8DIRECT(a,0);return 0;
}
int stage03_sdram_write(void *ctx,uint32_t a,uint8_t v) {
 (void)ctx;if(!allowed(a))return -1;IOWR_8DIRECT(a,0,v);return 0;
}
