#include "inspection_report.h"
#include "result_manager.h"
#include <string.h>
typedef struct { inspection_write write; void *context; int failed; } json_writer;
static void text(json_writer *writer, const char *value)
{
    if (!writer->failed && writer->write(writer->context, value, (unsigned)strlen(value)))
        writer->failed = 1;
}
static void number(json_writer *writer, uint32_t value)
{
    char buffer[10];
    unsigned count = 0, i;
    do { buffer[count++] = (char)('0' + value % 10u); value /= 10u; } while (value);
    for (i = 0; i < count / 2u; ++i) {
        char c = buffer[i]; buffer[i] = buffer[count-i-1u]; buffer[count-i-1u] = c;
    }
    if (!writer->failed && writer->write(writer->context, buffer, count)) writer->failed = 1;
}
static void quoted(json_writer *writer, const char *value)
{
    /* All strings come from the fixed schema and enums. */
    text(writer, "\""); text(writer, value); text(writer, "\"");
}
const char *inspection_state_name(inspection_state state)
{
    static const char *names[] = { "IDLE", "CONFIGURING", "RUNNING", "SUCCESS",
                                  "INVALID", "OVERFLOW", "DMA_ERROR" };
    return (unsigned)state < 7u ? names[state] : "INVALID";
}
const char *inspection_error_name(inspection_error error)
{
    static const char *names[] = { "NONE", "CONFIGURATION", "PROTOCOL_ERROR", "REGION_OVERFLOW",
        "DMA_FAILURE", "SOFTWARE_TIMEOUT", "RESULT_INVALID", "HARDWARE_CHANGED", "CANCELLED" };
    return (unsigned)error < 9u ? names[error] : "UNKNOWN";
}
int inspection_report_json(const inspection_report *r, inspection_write write, void *context)
{
    json_writer w;
    unsigned i, qualifying = 0;
    int valid = r->status == INS_SUCCESS && r->results_valid;
    const inspection_policy *policy = &r->config.policy;
    if (!write || r->defect_count > INSPECTION_MAX_DEFECTS) return INS_E_IO;
    w.write = write; w.context = context; w.failed = 0;
    if (valid && policy->enabled) {
        for (i = 0; i < r->defect_count; ++i) {
            inspection_defect item;
            unsigned area;
            if (result_manager_get(r,i,&item)) return INS_E_RESULT;
            area = item.area;
            if((i&3u)==0) text(&w, ""); /* UART service without emitting bytes. */
            if (area >= policy->min_area && (!policy->max_area || area <= policy->max_area))
                ++qualifying;
        }
    }
    text(&w, "{\"schema_version\":\"pcb-inspection/0.7.0\",\"task_id\":"); number(&w, r->task_id);
    text(&w, ",\"hardware_task_id\":");
    if (r->hardware_id_valid) number(&w, r->hardware_task_id); else text(&w, "null");
    text(&w, ",\"status\":"); quoted(&w, inspection_state_name(r->status));
    text(&w, ",\"results_valid\":"); text(&w, valid ? "true" : "false");
    text(&w, ",\"cleanup_pending\":"); text(&w, r->cleanup_pending ? "true" : "false");
    text(&w, ",\"time\":{\"clock\":\"uptime\",\"utc\":null,\"start_ticks\":"); number(&w, r->start_ticks);
    text(&w, ",\"elapsed_ticks\":"); number(&w, r->elapsed_ticks);
    text(&w, ",\"ticks_per_second\":"); number(&w, r->ticks_per_second);
    text(&w, "},\"image\":{\"width\":"); number(&w, r->config.images.golden.width);
    text(&w, ",\"height\":"); number(&w, r->config.images.golden.height);
    text(&w, ",\"golden_address\":"); number(&w, r->config.images.golden.address);
    text(&w, ",\"test_address\":"); number(&w, r->config.images.test.address);
    text(&w, "},\"threshold\":"); number(&w, r->config.threshold);
    text(&w, ",\"morphology\":"); quoted(&w, r->config.morphology == MORPH_DILATION ? "DILATION" : "EROSION");
    text(&w, ",\"coordinate_system\":\"original_pixels\",\"crop_offset\":3,\"algorithm\":\"S5_64\"");
    text(&w, ",\"centroid_status\":\"UNAVAILABLE_HARDWARE_SUM_XY\"");
    text(&w, ",\"policy\":{\"enabled\":"); text(&w, policy->enabled ? "true" : "false");
    text(&w, ",\"min_area\":"); number(&w, policy->min_area);
    text(&w, ",\"max_area\":"); number(&w, policy->max_area);
    text(&w, ",\"allowed_count\":"); number(&w, policy->allowed_count);
    text(&w, "},\"decision\":");
    quoted(&w, valid && policy->enabled ? (qualifying > policy->allowed_count ? "NG" : "OK") : "UNASSESSED");
    text(&w, ",\"qualifying_defect_count\":");
    if (valid && policy->enabled) number(&w, qualifying); else text(&w, "null");
    text(&w, ",\"defect_count\":");
    if (valid) number(&w, r->defect_count); else text(&w, "null");
    text(&w, ",\"defects\":[");
    if (valid) for (i = 0; i < r->defect_count; ++i) {
        inspection_defect item;
        const inspection_defect *d = &item;
        if (result_manager_get(r,i,&item)) return INS_E_RESULT;
        if (i) text(&w, ",");
        text(&w, "{\"label\":"); number(&w, d->label);
        text(&w, ",\"x_min\":"); number(&w, d->x_min);
        text(&w, ",\"y_min\":"); number(&w, d->y_min);
        text(&w, ",\"x_max\":"); number(&w, d->x_max);
        text(&w, ",\"y_max\":"); number(&w, d->y_max);
        text(&w, ",\"area\":"); number(&w, d->area);
        /* The accepted hardware exports no centroid accumulators. */
        text(&w, ",\"centroid_x\":null,\"centroid_y\":null");
        text(&w, "}");
    }
    text(&w, "],\"error\":{\"code\":"); quoted(&w, inspection_error_name(r->error));
    text(&w, ",\"hardware_flags\":"); number(&w, r->hardware_flags);
    text(&w, "}}\n");
    return w.failed ? INS_E_IO : INS_OK;
}
