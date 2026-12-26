#include "local.h"
/* Stage5 internal control only. No formal PCB8 task/report implementation. */
#include "image_stage5.h"
#include <string.h>
void image_stage5_init(image_stage5 *s,const hardware_controller *hw){memset(s,0,sizeof(*s));s->hw=*hw;}
int image_stage5_busy(const image_stage5 *s){
 return s->active||(image_dma_status(&s->hw)&(DMA_BUSY|DMA_PENDING|DMA_RESETTING))||
  (hardware_read(&s->hw,HW_DT_BASE,1)&1u)||(hardware_read(&s->hw,HW_MORPH_BASE,1)&1u)||
  (hardware_read(&s->hw,HW_CCL_BASE,1)&1u)||hardware_read(&s->hw,HW_CCL_BASE,4);
}
int image_stage5_start(image_stage5 *s,const image_receiver *r,const stage5_config *cfg,uint32_t now){
 image_pair pair;dma_config dma;
 if(hardware_read(&s->hw,HW_DMA_BASE,11)!=LF_HARDWARE_ID || hardware_read(&s->hw,HW_DMA_BASE,12)!=LF_MAX_DIM)return -1;
 if(!cfg||image_stage5_busy(s)||cfg->threshold!=32||cfg->morphology!=1||!cfg->timeout_ms||
  cfg->timeout_ms>0x7fffffffu||cfg->policy_enabled>1||cfg->min_area>65535||cfg->max_area>65535||
  (cfg->policy_enabled&&(!cfg->min_area||(cfg->max_area&&cfg->max_area<cfg->min_area))))return -1;
 if(image_receiver_pair(r,&pair)!=INS_OK)return -1;
 if(image_dma_reset_idle(&s->hw))return -1;
 dma.golden=pair.golden.address;dma.test=pair.test.address;
 dma.width=pair.golden.width;dma.height=pair.golden.height;dma.timeout=50000;
 if(image_dma_configure(&s->hw,&dma))return -1;
 s->config=*cfg;s->width=dma.width;s->height=dma.height;
 s->expected_pixels=dma.width*dma.height;s->cropped_pixels=(dma.width-6)*(dma.height-6);
 s->count=s->qualifying_count=s->valid=s->error_code=s->abort_sent=0;
 s->started_ms=now;s->result=ST5_RUNNING;
 hardware_write(&s->hw,HW_DT_BASE,2,dma.width);
 hardware_write(&s->hw,HW_MORPH_BASE,2,dma.height);
 hardware_write(&s->hw,HW_CCL_BASE,2,dma.width-6);hardware_write(&s->hw,HW_CCL_BASE,3,dma.height-6);
 hardware_write(&s->hw,HW_CCL_BASE,0,3);hardware_write(&s->hw,HW_ROUTE_BASE,0,1);
 s->active=1;
 c1_stamp(0);
 if(image_dma_start(&s->hw)){s->result=ST5_ERROR;s->error_code=ST5_E_DMA;return -1;}
 return 0;
}
static void snapshot(image_stage5 *s){
 s->dma_status=image_dma_status(&s->hw);s->dt_status=hardware_read(&s->hw,HW_DT_BASE,1);
 s->morph_status=hardware_read(&s->hw,HW_MORPH_BASE,1);s->ccl_status=hardware_read(&s->hw,HW_CCL_BASE,1);
 s->dma_pixels=hardware_read(&s->hw,HW_DMA_BASE,DMA_PIXELS);s->dt_pixels=hardware_read(&s->hw,HW_DT_BASE,3);
 s->morph_pixels=hardware_read(&s->hw,HW_MORPH_BASE,3);s->ccl_pixels=hardware_read(&s->hw,HW_CCL_BASE,15);
 s->requests=hardware_read(&s->hw,HW_DMA_BASE,DMA_REQUESTS);s->responses=hardware_read(&s->hw,HW_DMA_BASE,DMA_RESPONSES);
 s->region_count=hardware_read(&s->hw,HW_CCL_BASE,5);
}
static int collect_one(image_stage5 *s){
 uint32_t a[6],i,w=s->width-6,h=s->height-6;stage5_candidate *d;
 if(!hardware_read(&s->hw,HW_CCL_BASE,4))return 0;
 if(s->count>=ST5_CAPACITY)return -1;
#ifdef C1_LOCAL
 extern volatile uint32_t perf8_data[];
 uint32_t perf_start=cycles();
#endif
 for(i=0;i<6;i++)a[i]=hardware_read(&s->hw,HW_CCL_BASE,6+i);
 if(!a[0]||a[0]>65535||a[1]>a[3]||a[2]>a[4]||a[3]>=w||a[4]>=h||!a[5]||a[5]>(a[3]-a[1]+1)*(a[4]-a[2]+1))return -1;
 for(i=0;i<s->count;i++){if(s->candidates[i].label==a[0])return -1;if((i&7u)==0&&s->hw.service_uart)s->hw.service_uart(s->hw.context);}
 d=&s->candidates[s->count];d->label=(uint16_t)a[0];d->x_min=(uint16_t)(a[1]+3);d->y_min=(uint16_t)(a[2]+3);
 d->x_max=(uint16_t)(a[3]+3);d->y_max=(uint16_t)(a[4]+3);d->area=a[5];
 /* Retain every raw RTL candidate. Old policy only counts qualifying areas. */
 if(s->config.policy_enabled&&a[5]>=s->config.min_area&&(!s->config.max_area||a[5]<=s->config.max_area))s->qualifying_count++;
 hardware_write(&s->hw,HW_CCL_BASE,12,1);s->count++;
#ifdef C1_LOCAL
 perf8_data[17]+=perf_start-cycles();
#endif
 return 0;
}
static void fail(image_stage5 *s,uint32_t result,uint32_t error){s->result=result;s->error_code=error;s->valid=0;}
void image_stage5_poll(image_stage5 *s,uint32_t now){
 uint32_t status;
 if(!s->active)return;
 if(s->result==ST5_RUNNING){
  snapshot(s);
  if(s->dt_pixels)c1_stamp(6);
  if(s->ccl_pixels)c1_stamp(7);
  if(s->dma_status&DMA_DONE)c1_stamp(1);
  if(s->dt_status&8u)c1_stamp(2);
  if(s->ccl_status&2u)c1_stamp(3);
  if(s->dma_status&(DMA_ERROR|DMA_ABORTED|DMA_TIMED_OUT))fail(s,ST5_ERROR,ST5_E_DMA);
  else if((s->dt_status&32u)||(s->morph_status&4u)||(s->ccl_status&4u))fail(s,ST5_ERROR,ST5_E_PROTOCOL);
  else if(s->ccl_status&8u)fail(s,ST5_OVERFLOW,ST5_E_OVERFLOW);
  else if((uint32_t)(now-s->started_ms)>=s->config.timeout_ms)fail(s,ST5_TIMEOUT,ST5_E_TIMEOUT);
  else if(collect_one(s))fail(s,ST5_ERROR,ST5_E_RESULT);
  else if(!(s->dma_status&(DMA_BUSY|DMA_PENDING|DMA_RESETTING))&&(s->dma_status&DMA_DONE)&&
   !(s->dt_status&1u)&&(s->dt_status&8u)&&(s->morph_status&3u)==2u&&(s->ccl_status&3u)==2u&&
   !hardware_read(&s->hw,HW_CCL_BASE,4)){
   if(s->dma_pixels!=s->expected_pixels||s->dt_pixels!=s->expected_pixels||s->morph_pixels!=s->cropped_pixels||
    s->ccl_pixels!=s->cropped_pixels||s->requests!=((s->expected_pixels+1u)&~1u)||s->responses!=s->requests||s->region_count!=s->count)
    fail(s,ST5_ERROR,ST5_E_RESULT);
   else{s->valid=1;s->result=ST5_SUCCESS;s->active=0;return;}
  }
 }
 if(s->result!=ST5_RUNNING){
  status=image_dma_status(&s->hw);
  if((status&(DMA_BUSY|DMA_PENDING))&&!s->abort_sent){image_dma_abort(&s->hw);s->abort_sent=1;}
  /* Do not reset a pending bus command. Keep upload lock until safe pipeline cleanup. */
  status=image_dma_status(&s->hw);
  if(!(status&(DMA_BUSY|DMA_PENDING|DMA_RESETTING))&&!image_dma_reset_idle(&s->hw))s->active=0;
 }
}
const stage5_candidate *image_stage5_get(const image_stage5 *s,unsigned i){return s->valid&&s->result==ST5_SUCCESS&&i<s->count?&s->candidates[i]:0;}
