#ifndef INSPECTION_REPORT_H
#define INSPECTION_REPORT_H
#include "inspection_types.h"
typedef int (*inspection_write)(void *context, const char *data, unsigned length);
const char *inspection_state_name(inspection_state state);
const char *inspection_error_name(inspection_error error);
int inspection_report_json(const inspection_report *report, inspection_write write, void *context);
#endif
