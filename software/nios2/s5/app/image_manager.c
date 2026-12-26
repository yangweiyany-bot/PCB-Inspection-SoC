#include "image_manager.h"
#include <string.h>
static uint32_t image_bytes(const image_buffer *image)
{
    uint32_t pixels = (uint32_t)image->width * image->height;
    return (pixels + 1u) & ~1u; /* DMA reads a padded 16-bit final word. */
}
static int buffer_valid(const image_buffer *image)
{
    uint32_t bytes;
    if (image->width < 7u || image->width > LF_MAX_DIM ||
        image->height < 7u || image->height > LF_MAX_DIM) return 0;
    bytes = image_bytes(image);
    if ((image->address & 1u) || image->address < SDRAM_BEGIN ||
        image->address >= SDRAM_END || bytes > SDRAM_END - image->address) return 0;
    /* Retain V0.2 Difference/Binary buffers and the V0.7 software workspace. */
    return !(image->address < INSPECTION_RESERVED_END && image->address + bytes > 0x01200000u);
}
static int overlap(const image_buffer *a, const image_buffer *b)
{
    return a->address < b->address + image_bytes(b) &&
           b->address < a->address + image_bytes(a);
}
void image_manager_init(image_manager *manager) { memset(manager, 0, sizeof(*manager)); }
int image_manager_validate(const image_pair *images)
{
    if (!images || !buffer_valid(&images->golden) || !buffer_valid(&images->test))
        return INS_E_RANGE;
    if (images->golden.width != images->test.width ||
        images->golden.height != images->test.height) return INS_E_CONFIG;
    return overlap(&images->golden, &images->test) ? INS_E_OVERLAP : INS_OK;
}
int image_manager_reserve(image_manager *manager, uint32_t owner, const image_pair *images)
{
    unsigned i;
    int slot = -1, rc = image_manager_validate(images);
    if (rc) return rc;
    if (!owner) return INS_E_CONFIG;
    for (i = 0; i < IMAGE_GROUPS; ++i) {
        const image_reservation *entry = &manager->groups[i];
        if (entry->owner == owner) slot = (int)i;
        if (!entry->owner) {
            if (slot < 0) slot = (int)i;
            continue;
        }
        if (entry->owner == owner) continue;
        if (overlap(&images->golden, &entry->images.golden) ||
            overlap(&images->golden, &entry->images.test) ||
            overlap(&images->test, &entry->images.golden) ||
            overlap(&images->test, &entry->images.test)) return INS_E_OVERLAP;
    }
    if (slot < 0) return INS_E_CAPACITY;
    manager->groups[slot].owner = owner;
    manager->groups[slot].images = *images;
    return INS_OK;
}
void image_manager_release(image_manager *manager, uint32_t owner)
{
    unsigned i;
    for (i = 0; i < IMAGE_GROUPS; ++i)
        if (manager->groups[i].owner == owner) manager->groups[i].owner = 0;
}
uint32_t image_manager_occupied_bytes(const image_manager *manager)
{
    uint32_t bytes = 0;
    unsigned i;
    for (i = 0; i < IMAGE_GROUPS; ++i)
        if (manager->groups[i].owner)
            bytes += image_bytes(&manager->groups[i].images.golden) +
                     image_bytes(&manager->groups[i].images.test);
    return bytes;
}
