#ifndef C1_LOCAL_H
#define C1_LOCAL_H
#ifdef C1_LOCAL
#include "integration_controller.h"
uint32_t cycles(void);
void c1_stamp(unsigned);
void local_step(integration_controller *,uint32_t,int);
unsigned local_led(uint32_t);
#else
#define c1_stamp(n) ((void)0)
#endif
#endif
