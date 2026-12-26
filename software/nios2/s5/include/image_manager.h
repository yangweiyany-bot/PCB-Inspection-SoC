#ifndef IMAGE_MANAGER_H
#define IMAGE_MANAGER_H
#include "inspection_types.h"
typedef struct { uint32_t owner; image_pair images; } image_reservation;
typedef struct { image_reservation groups[IMAGE_GROUPS]; } image_manager;
void image_manager_init(image_manager *manager);
int image_manager_validate(const image_pair *images);
int image_manager_reserve(image_manager *manager, uint32_t owner, const image_pair *images);
void image_manager_release(image_manager *manager, uint32_t owner);
uint32_t image_manager_occupied_bytes(const image_manager *manager);
#endif
