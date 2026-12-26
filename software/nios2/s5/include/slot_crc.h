#ifndef SLOT_CRC_H
#define SLOT_CRC_H
#include "image_transfer.h"
#ifdef STAGE04_HOST
uint8_t test_load_byte(uint32_t a);
uint16_t test_load_half(uint32_t a);
#define SLOT_BYTE(a) test_load_byte(a)
#define SLOT_HALF(a) test_load_half(a)
#else
#include "system.h"
#include "io.h"
#if ALT_CPU_BIG_ENDIAN || ALT_CPU_DCACHE_SIZE || SDRAM_SDRAM_DATA_WIDTH != 16
#error Review_slot_access_semantics
#endif
#define SLOT_BYTE(a) IORD_8DIRECT(a,0)
#define SLOT_HALF(a) IORD_16DIRECT(a,0)
#endif

/* One immutable range, checked before any MMIO. Never include DMA padding. */
static inline int slot_crc(unsigned image,uint32_t a,uint32_t n,uint32_t *out)
{
    uint32_t crc=0xffffffffu;
    if (!n || !image_range_valid(image,a,n)) return -1;
    if (a & 1u) {
        crc=image_crc_update(crc,SLOT_BYTE(a));
        ++a; --n;
    }
    while (n >= 2u) {
        uint16_t pair=SLOT_HALF(a);
        crc=image_crc_update(crc,(uint8_t)pair);
        crc=image_crc_update(crc,(uint8_t)(pair >> 8));
        a+=2u; n-=2u;
    }
    if (n) crc=image_crc_update(crc,SLOT_BYTE(a));
    *out=crc ^ 0xffffffffu;
    return 0;
}
#endif
