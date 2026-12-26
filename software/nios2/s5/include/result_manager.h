#ifndef RESULT_MANAGER_H
#define RESULT_MANAGER_H
#include "hardware_controller.h"
void result_manager_clear(inspection_report *report);
int result_manager_collect(const hardware_controller *hw, inspection_report *report);
int result_manager_get(const inspection_report *,unsigned,inspection_defect *);
#endif
