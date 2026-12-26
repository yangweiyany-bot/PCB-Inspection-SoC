#include "task_manager.h"
#include "result_manager.h"
#include "image_pair_dma.h"
#include "image_stage5.h"
#include <string.h>
static void fail_task(task_manager *m,inspection_state state,inspection_error error,hardware_snapshot h)
{
    m->state=state;m->report.status=state;m->report.error=error;m->report.hardware_flags=h.flags;
    m->report.elapsed_ticks=m->started?m->hardware->ticks(m->hardware->context)-m->report.start_ticks:0;
    result_manager_clear(&m->report);
    if(m->started) hardware_cancel(m->hardware);
    m->report.cleanup_pending=(hardware_status(m->hardware).status&HW_BUSY)!=0;
}
void task_manager_init(task_manager *m,hardware_controller *hw,image_manager *images)
{
    memset(m,0,sizeof(*m));m->hardware=hw;m->images=images;
}
int task_manager_create(task_manager *m,uint32_t *id)
{
    if(m->state!=INS_IDLE) return INS_E_STATE;
    if(hardware_status(m->hardware).status&HW_BUSY) return INS_E_BUSY;
    memset(&m->report,0,sizeof(m->report));
    if(++m->next_id==0) ++m->next_id;
    m->report.task_id=m->next_id;m->report.status=INS_CONFIGURING;
    m->report.ticks_per_second=m->hardware->tick_hz(m->hardware->context);
    m->state=INS_CONFIGURING;m->configured=0;m->started=0;*id=m->next_id;
    return INS_OK;
}
int task_manager_configure(task_manager *m,const inspection_config *config)
{
    int rc;
    if(m->state==INS_RUNNING || (hardware_status(m->hardware).status&HW_BUSY)) return INS_E_BUSY;
    if(m->state!=INS_CONFIGURING) return INS_E_STATE;
    m->configured=0;m->report.error=ERROR_CONFIGURATION;
    if(!config || config->threshold!=32u ||
       config->morphology!=MORPH_DILATION ||
       !config->timeout_ticks || config->timeout_ticks>0x7fffffffu || config->policy.enabled>1u ||
       (config->policy.enabled && (!config->policy.min_area ||
       (config->policy.max_area && config->policy.max_area<config->policy.min_area) ||
       config->policy.allowed_count>INSPECTION_MAX_DEFECTS))) return INS_E_CONFIG;
    rc=image_manager_reserve(m->images,m->report.task_id,&config->images);
    if(rc) return rc;
    m->report.config=*config;m->report.error=ERROR_NONE;m->configured=1;
    return INS_OK;
}
int task_manager_start(task_manager *m)
{
    uint32_t id;int rc;
    if(m->state==INS_RUNNING || (hardware_status(m->hardware).status&HW_BUSY)) return INS_E_BUSY;
    if(m->state!=INS_CONFIGURING || !m->configured) return INS_E_STATE;
    rc=hardware_configure(m->hardware,&m->report.config);
    if(rc) return rc;
    m->report.start_ticks=m->hardware->ticks(m->hardware->context);
    m->started=1; /* A rejected/failed start may still require draining the DMA. */
    rc=hardware_start(m->hardware,&id);
    if(rc) {fail_task(m,INS_DMA_ERROR,ERROR_DMA,hardware_status(m->hardware));return rc;}
    m->report.hardware_task_id=0;m->report.hardware_id_valid=0;m->started=1;
    m->report.status=INS_RUNNING;m->state=INS_RUNNING;result_manager_clear(&m->report);
    return INS_OK;
}
inspection_state task_manager_poll(task_manager *m)
{
    hardware_controller *hw=m->hardware;inspection_report *r=&m->report;
    hardware_snapshot h;uint32_t code,pixels,cropped,requests;
    if(m->state!=INS_RUNNING) {
        if(r->cleanup_pending) {h=hardware_status(hw);r->cleanup_pending=(h.status&HW_BUSY)!=0;}
        return m->state;
    }
    h=hardware_status(hw);code=h.status&7u;
    r->elapsed_ticks=hw->ticks(hw->context)-r->start_ticks;
    if(hw->processing->result==ST5_TIMEOUT) fail_task(m,INS_INVALID,ERROR_TIMEOUT,h);
    else if(hw->processing->result==ST5_ERROR&&hw->processing->error_code==ST5_E_RESULT) fail_task(m,INS_INVALID,ERROR_RESULT,h);
    else if(code==HW_DMA_ERROR) fail_task(m,INS_DMA_ERROR,ERROR_DMA,h);
    else if(code==HW_INVALID) fail_task(m,INS_INVALID,ERROR_PROTOCOL,h);
    else if(code==HW_OVERFLOW) fail_task(m,INS_OVERFLOW,ERROR_OVERFLOW,h);
    else if(result_manager_collect(hw,r)!=INS_OK) fail_task(m,INS_INVALID,ERROR_RESULT,h);
    else {
        h=hardware_status(hw);code=h.status&7u;
        if(code==HW_SUCCESS && !(h.status&HW_BUSY)) {
            pixels=(uint32_t)r->config.images.golden.width*r->config.images.golden.height;
            cropped=(uint32_t)(r->config.images.golden.width-6u)*(r->config.images.golden.height-6u);
            requests=(pixels+1u)&~1u;
            if(h.flags || hardware_read(hw,HW_DMA_BASE,DMA_PIXELS)!=pixels ||
               hardware_read(hw,HW_DMA_BASE,DMA_REQUESTS)!=requests ||
               hardware_read(hw,HW_DMA_BASE,DMA_RESPONSES)!=requests ||
               hardware_read(hw,HW_DT_BASE,3)!=pixels || hardware_read(hw,HW_MORPH_BASE,3)!=cropped ||
               hardware_read(hw,HW_CCL_BASE,15)!=cropped || hardware_read(hw,HW_CCL_BASE,5)!=r->raw_count)
                fail_task(m,INS_INVALID,ERROR_RESULT,h);
            else {r->results_valid=1;r->status=INS_SUCCESS;m->state=INS_SUCCESS;}
        } else if(code==HW_DMA_ERROR) fail_task(m,INS_DMA_ERROR,ERROR_DMA,h);
        else if(code==HW_INVALID) fail_task(m,INS_INVALID,ERROR_PROTOCOL,h);
        else if(code==HW_OVERFLOW) fail_task(m,INS_OVERFLOW,ERROR_OVERFLOW,h);
        else if(code!=HW_RUNNING) fail_task(m,INS_INVALID,ERROR_HARDWARE_CHANGED,h);
        else if(r->elapsed_ticks>=r->config.timeout_ticks) fail_task(m,INS_INVALID,ERROR_TIMEOUT,h);
    }
    return m->state;
}
int task_manager_cancel(task_manager *m)
{
    if(m->state!=INS_RUNNING && m->state!=INS_CONFIGURING) return INS_E_STATE;
    fail_task(m,INS_INVALID,ERROR_CANCELLED,hardware_status(m->hardware));return INS_OK;
}
int task_manager_finish(task_manager *m)
{
    if(m->state==INS_IDLE || m->state==INS_RUNNING) return INS_E_STATE;
    if(hardware_status(m->hardware).status&HW_BUSY) return INS_E_BUSY;
    m->report.cleanup_pending=0;image_manager_release(m->images,m->report.task_id);
    m->state=INS_IDLE;m->configured=0;m->started=0;return INS_OK;
}
const inspection_report *task_manager_report(const task_manager *m) {return &m->report;}
