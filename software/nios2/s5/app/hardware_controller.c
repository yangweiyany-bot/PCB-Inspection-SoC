/* Preserve old task API, delegate movement/CCL collection to actual Stage5 core. */
#include "hardware_controller.h"
#include "image_stage5.h"
void hardware_controller_init(hardware_controller *h){h->cleanup_active=0;}
hardware_snapshot hardware_status(hardware_controller *h){
 image_stage5 *p=h->processing;hardware_snapshot s={HW_IDLE,0,0};uint32_t busy;
 if(!p)return s;
 busy=image_stage5_busy(p);h->cleanup_active=p->active&&p->result!=ST5_RUNNING;
 s.flags=(p->dma_status&0x4cu)|((p->dt_status&32u)<<8)|((p->morph_status&4u)<<16)|((p->ccl_status&12u)<<24);
 if(p->result==ST5_RUNNING)s.status=HW_RUNNING;
 else if(p->result==ST5_SUCCESS)s.status=p->valid?HW_SUCCESS:HW_INVALID;
 else if(p->result==ST5_OVERFLOW)s.status=HW_OVERFLOW;
 else if(p->result==ST5_TIMEOUT)s.status=HW_INVALID;
 else if(p->result==ST5_ERROR)s.status=p->error_code==ST5_E_DMA?HW_DMA_ERROR:HW_INVALID;
 if(busy)s.status|=HW_BUSY;
 return s;
}
int hardware_configure(hardware_controller *h,const inspection_config *c){
 image_pair pair;
 if(!c||!h->processing||image_stage5_busy(h->processing))return INS_E_BUSY;
 if(image_receiver_pair(h->receiver,&pair)!=INS_OK)return INS_E_STATE;
 if(pair.golden.address!=c->images.golden.address||pair.test.address!=c->images.test.address||
  pair.golden.width!=c->images.golden.width||pair.golden.height!=c->images.golden.height)return INS_E_CONFIG;
 h->threshold=c->threshold;h->morphology=c->morphology;h->timeout_ms=c->timeout_ticks;
 h->policy_enabled=c->policy.enabled;h->min_area=c->policy.min_area;h->max_area=c->policy.max_area;
 return INS_OK;
}
int hardware_start(hardware_controller *h,uint32_t *id){
 stage5_config c={h->threshold,h->morphology,h->timeout_ms,h->policy_enabled,h->min_area,h->max_area};
 *id=0;return image_stage5_start(h->processing,h->receiver,&c,h->ticks(h->context))?INS_E_IO:INS_OK;
}
void hardware_cancel(hardware_controller *h){
 image_stage5 *p=h->processing;
 if(p->result==ST5_RUNNING){p->result=ST5_ERROR;p->error_code=ST5_E_PROTOCOL;p->valid=0;}
 image_stage5_poll(p,h->ticks(h->context));h->cleanup_active=p->active!=0;
}
