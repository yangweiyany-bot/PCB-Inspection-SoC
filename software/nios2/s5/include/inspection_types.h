#ifndef INSPECTION_TYPES_H
#define INSPECTION_TYPES_H
#include "largeframe_profile.h"
#include <stdint.h>
#define INSPECTION_MAX_DEFECTS 256u
#define IMAGE_GROUPS 2u
#define SDRAM_BEGIN 0x01000000u
#define SDRAM_END 0x02000000u
#define INSPECTION_WORKSPACE_BASE 0x01202000u
#define INSPECTION_WORKSPACE_END 0x01204000u
#define INSPECTION_RESERVED_END 0x01214000u
typedef enum { INS_IDLE, INS_CONFIGURING, INS_RUNNING, INS_SUCCESS,
               INS_INVALID, INS_OVERFLOW, INS_DMA_ERROR } inspection_state;
typedef enum { INS_OK=0, INS_E_STATE=-1, INS_E_BUSY=-2, INS_E_CONFIG=-3,
               INS_E_RANGE=-4, INS_E_OVERLAP=-5, INS_E_CAPACITY=-6,
               INS_E_RESULT=-7, INS_E_IO=-8 } inspection_rc;
typedef enum { ERROR_NONE, ERROR_CONFIGURATION, ERROR_PROTOCOL, ERROR_OVERFLOW,
               ERROR_DMA, ERROR_TIMEOUT, ERROR_RESULT, ERROR_HARDWARE_CHANGED,
               ERROR_CANCELLED } inspection_error;
typedef enum { MORPH_EROSION=0, MORPH_DILATION=1 } morphology_mode;
typedef struct { uint32_t address; uint16_t width, height; } image_buffer;
typedef struct { image_buffer golden, test; } image_pair;
typedef struct {
    uint8_t enabled;
    uint16_t min_area, max_area, allowed_count; /* max_area=0 means no upper limit */
} inspection_policy;
typedef struct {
    image_pair images;
    uint16_t threshold;
    morphology_mode morphology;
    inspection_policy policy;
    uint32_t timeout_ticks; /* 1..INT32_MAX, measured with the injected clock */
} inspection_config;
typedef struct {
    uint16_t label, x_min, y_min, x_max, y_max;
    uint32_t area;
    uint16_t centroid_x_q8, centroid_y_q8; /* original coordinates, Q8.8 when available */
    uint8_t centroid_valid;
} inspection_defect;
typedef struct {
    uint32_t task_id, hardware_task_id;
    uint32_t start_ticks, elapsed_ticks, ticks_per_second, hardware_flags;
    inspection_state status;
    inspection_error error;
    inspection_config config;
    uint16_t defect_count;
    uint16_t raw_count;
    uint8_t selected[INSPECTION_MAX_DEFECTS]; /* indices 0..255 into raw CCL results */
    uint8_t hardware_id_valid, results_valid, cleanup_pending;
    const void *candidate_cache; /* Stage5 owns the single 256x16-byte array with uint32 area. */
} inspection_report;
#endif
