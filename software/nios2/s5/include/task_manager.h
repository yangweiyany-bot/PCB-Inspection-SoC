#ifndef TASK_MANAGER_H
#define TASK_MANAGER_H
#include "hardware_controller.h"
#include "image_manager.h"
typedef struct {
    hardware_controller *hardware;
    image_manager *images;
    inspection_state state;
    inspection_report report;
    uint32_t next_id;
    uint8_t configured,started;
} task_manager;
void task_manager_init(task_manager *manager, hardware_controller *hw, image_manager *images);
int task_manager_create(task_manager *manager, uint32_t *id);
int task_manager_configure(task_manager *manager, const inspection_config *config);
int task_manager_start(task_manager *manager);
inspection_state task_manager_poll(task_manager *manager);
int task_manager_cancel(task_manager *manager);
int task_manager_finish(task_manager *manager);
const inspection_report *task_manager_report(const task_manager *manager);
#endif
