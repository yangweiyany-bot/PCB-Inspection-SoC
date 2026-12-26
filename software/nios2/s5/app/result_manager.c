#include "local.h"
#include "result_manager.h"
#include "image_stage5.h"
void result_manager_clear(inspection_report *r){r->results_valid=0;r->defect_count=0;r->raw_count=0;r->candidate_cache=0;}
int result_manager_collect(const hardware_controller *h,inspection_report *r){
 const image_stage5 *p=h->processing;
 if(p->result!=ST5_SUCCESS)return INS_OK;
 if(!p->valid||p->active||p->count>INSPECTION_MAX_DEFECTS)return INS_E_RESULT;
 c1_stamp(4);
 r->candidate_cache=p->candidates;
 r->raw_count=(uint16_t)p->count;
 r->defect_count=0;
 for(unsigned i=0;i<p->count;i++){
  const stage5_candidate *c=&p->candidates[i];
  if(c->area>=64u && c->x_max>=c->x_min+5u && c->y_max>=c->y_min+5u)
   r->selected[r->defect_count++]=(uint8_t)i;
 }
 c1_stamp(5);
 return INS_OK;
}
int result_manager_get(const inspection_report *r,unsigned i,inspection_defect *d){
 const stage5_candidate *source=r->candidate_cache;uint32_t w=r->config.images.golden.width,h=r->config.images.golden.height;
 if(!source||i>=r->defect_count||i>=INSPECTION_MAX_DEFECTS)return INS_E_RESULT;
 if(r->selected[i]>=r->raw_count)return INS_E_RESULT;
 source+=r->selected[i];
 if(!source->label||source->x_min<3||source->y_min<3||source->x_min>source->x_max||source->y_min>source->y_max||
  source->x_max>w-4||source->y_max>h-4||!source->area||source->area>(source->x_max-source->x_min+1u)*(source->y_max-source->y_min+1u))return INS_E_RESULT;
 d->label=source->label;d->x_min=source->x_min;d->y_min=source->y_min;d->x_max=source->x_max;d->y_max=source->y_max;d->area=source->area;
 d->centroid_valid=0;d->centroid_x_q8=d->centroid_y_q8=0;
 return INS_OK; /* Coordinates already original-image; no further shift. */
}
