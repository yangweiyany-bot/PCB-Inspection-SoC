#include "hardware_controller.h"
uint32_t hardware_read(const hardware_controller *h,uint32_t base,unsigned word){return h->read(h->context,base+word*4u);}
void hardware_write(const hardware_controller *h,uint32_t base,unsigned word,uint32_t value){h->write(h->context,base+word*4u,value);}
