/* Stage6: old formal PCB8 task/report lifecycle over the proven Stage5 core. */
#include "system.h"
#include "local.h"
#include "nios2.h"
#include "io.h"
#include "altera_avalon_uart_regs.h"
#include "altera_avalon_timer_regs.h"
#include "integration_controller.h"
#include "image_stage5.h"
#include "uart_rx_stream.h"
#include "stage4_debug.h"
#include "stage5_debug.h"
#include <string.h>
#if UART_BAUD!=115200 || UART_DATA_BITS!=8 || UART_PARITY!='N' || UART_STOP_BITS!=1 || ALT_CPU_FREQ!=50000000 || RAM_SPAN!=32768 || ALT_CPU_DCACHE_SIZE!=0
#error Unexpected_frozen_hardware_configuration
#endif
typedef char report_range_safe[(INSPECT_REPORT_BASE>=INSPECTION_WORKSPACE_END&&INSPECT_REPORT_BASE+INSPECT_REPORT_CAPACITY==INSPECTION_RESERVED_END&&INSPECTION_RESERVED_END<=SDRAM_END)?1:-1];
volatile uint32_t g_exception_ea,g_exception_estatus,g_exception_seen;
struct uart_stats {uint32_t rx,tx,roe,fe,pe,brk,toe,frames,ack,nack,unsupported,tx_busy,tx_written,tx_finished,max_gap_cycles,max_handler_cycles;};
volatile struct uart_stats g_stage06_stats;
static integration_controller controller __attribute__((section(".stage6a_workspace"),aligned(4)));
static image_stage5 processing __attribute__((section(".stage6a_workspace"),aligned(4)));
#ifdef LEGACY_MAILBOX
static dma_stage4 dma_control;
volatile stage4_debug g_stage04_mailbox;
volatile stage5_debug g_stage05_mailbox;
static unsigned debug5_rejected;
#endif
static uint32_t ms,remainder,previous,uart_previous;
static unsigned tx_pending_tmt;
struct stage6a_debug {uint32_t schema,manager_state,locked,cleanup_pending,report_ready,acknowledged,report_error,request_id,task_id,report_size,max_rx_batch_cycles,main_loops;};
volatile struct stage6a_debug g_stage6a_debug;
static void debug_summary(void){
 g_stage6a_debug.schema=0x060a0001u;g_stage6a_debug.manager_state=controller.manager.state;
 g_stage6a_debug.locked=controller.locked;g_stage6a_debug.cleanup_pending=controller.manager.report.cleanup_pending;
 g_stage6a_debug.report_ready=controller.report_ready;g_stage6a_debug.acknowledged=controller.report_acknowledged;
 g_stage6a_debug.report_error=controller.report_error;g_stage6a_debug.request_id=controller.request_id;
 g_stage6a_debug.task_id=controller.manager.report.task_id;g_stage6a_debug.report_size=controller.report_size;
 g_stage6a_debug.main_loops++;
}
int stage03_sdram_read(void *,uint32_t,uint8_t *);
int stage03_sdram_write(void *,uint32_t,uint8_t);
uint32_t cycles(void){uint32_t lo,hi;IOWR_ALTERA_AVALON_TIMER_SNAPL(TIMER_BASE,0);lo=IORD_ALTERA_AVALON_TIMER_SNAPL(TIMER_BASE);hi=IORD_ALTERA_AVALON_TIMER_SNAPH(TIMER_BASE);return (hi<<16)|(lo&65535u);}
static void clock_update(void){uint32_t current=cycles(),delta=previous-current;previous=current;remainder+=delta;ms+=remainder/50000u;remainder%=50000u;}
static uint32_t ticks(void *c){(void)c;clock_update();return ms;}
static uint32_t hz(void *c){(void)c;return 1000;}
static uint32_t mm_read(void*c,uint32_t a){(void)c;return IORD_32DIRECT(a,0);}
static void mm_write(void*c,uint32_t a,uint32_t v){(void)c;IOWR_32DIRECT(a,0,v);}
#ifdef LEGACY_MAILBOX
static int extra_busy(void*c){(void)c;return dma_stage4_busy(&dma_control);}
#endif
/* Individual 32-bit samples, cumulative since boot. No interrupt masking. */
static void rx_stats(uint32_t *v)
{
 v[0]=g_phase3b_rx.ring_high_water;
 v[1]=g_phase3b_rx.ring_drop;
 v[2]=g_phase3b_rx.dropped_rx_bytes;
 v[3]=g_phase3b_rx.stream_gaps;
 v[4]=g_phase3b_rx.roe;
 v[5]=g_phase3b_rx.fe;
 v[6]=g_phase3b_rx.pe;
 v[7]=g_phase3b_rx.brk;
 v[8]=g_phase3b_rx.toe;
 v[9]=g_phase3b_rx.budget_exhaustions;
 v[10]=g_phase3b_rx.fault;
}
static void response_observed(void*c,unsigned opcode){(void)c;if(opcode==IMG_ACK)g_stage06_stats.ack++;else if(opcode==IMG_NACK)g_stage06_stats.nack++;}
/* TX-only pump, also callable by JSON generation. RXDATA belongs to ISR.
 * max_gap_cycles measures this pump's interval, NOT IRQ response latency. */
static void service_uart(void*c){
 uint32_t status,at,delta;int byte;(void)c;clock_update();
 at=cycles();delta=uart_previous-at;uart_previous=at;if(delta>g_stage06_stats.max_gap_cycles)g_stage06_stats.max_gap_cycles=delta;
 status=IORD_ALTERA_AVALON_UART_STATUS(UART_BASE);
 if(tx_pending_tmt&&(status&32u)){tx_pending_tmt=0;g_stage06_stats.tx_finished++;}
 byte=integration_tx_byte(&controller);
 if(byte>=0&&(status&64u)){IOWR_ALTERA_AVALON_UART_TXDATA(UART_BASE,byte);g_stage06_stats.tx++;integration_tx_consume(&controller);if(controller.tx_position==controller.tx_size){tx_pending_tmt=1;g_stage06_stats.tx_written++;}}
}
#ifdef LEGACY_MAILBOX
static void debug_step(void){
 uint32_t req=g_stage04_mailbox.request_id;
 if(req&&req!=g_stage04_mailbox.processed_id&&!dma_control.active){
  g_stage04_mailbox.processed_id=req;
  if(controller.locked||image_stage5_busy(&processing)||dma_stage4_start(&dma_control,&controller.receiver,g_stage04_mailbox.leading_image,ms,g_stage04_mailbox.timeout_ms))dma_control.result=ST4_ERROR;
 }
 dma_stage4_poll(&dma_control,ms);
 g_stage04_mailbox.result=dma_control.result;g_stage04_mailbox.active=dma_control.active;
 g_stage04_mailbox.dma_status=dma_control.dma_status;g_stage04_mailbox.verify_status=dma_control.verify_status;
 g_stage04_mailbox.pixels=dma_control.pixels;g_stage04_mailbox.high_crc=dma_control.high_crc;g_stage04_mailbox.low_crc=dma_control.low_crc;
 g_stage04_mailbox.requests=dma_control.requests;g_stage04_mailbox.responses=dma_control.responses;
 req=g_stage05_mailbox.request_id;
 if(req&&req!=g_stage05_mailbox.processed_id){
  stage5_config cfg={g_stage05_mailbox.threshold,g_stage05_mailbox.morphology,g_stage05_mailbox.timeout_ms,g_stage05_mailbox.policy_enabled,g_stage05_mailbox.min_area,g_stage05_mailbox.max_area};
  g_stage05_mailbox.processed_id=req;
  debug5_rejected=controller.locked||dma_control.active||image_stage5_start(&processing,&controller.receiver,&cfg,ms);
  /* A rejected debug request must never corrupt a formal task's shared cache. */
 }
 g_stage05_mailbox.result=debug5_rejected?ST5_ERROR:processing.result;g_stage05_mailbox.error_code=debug5_rejected?ST5_E_RESULT:processing.error_code;
 g_stage05_mailbox.active=processing.active;g_stage05_mailbox.valid=debug5_rejected?0:processing.valid;
 g_stage05_mailbox.count=processing.count;g_stage05_mailbox.qualifying_count=processing.qualifying_count;
 g_stage05_mailbox.dma_status=processing.dma_status;g_stage05_mailbox.dt_status=processing.dt_status;g_stage05_mailbox.morph_status=processing.morph_status;g_stage05_mailbox.ccl_status=processing.ccl_status;
 g_stage05_mailbox.dma_pixels=processing.dma_pixels;g_stage05_mailbox.dt_pixels=processing.dt_pixels;g_stage05_mailbox.morph_pixels=processing.morph_pixels;g_stage05_mailbox.ccl_pixels=processing.ccl_pixels;
 g_stage05_mailbox.requests=processing.requests;g_stage05_mailbox.responses=processing.responses;g_stage05_mailbox.region_count=processing.region_count;
}
#endif
/* Uncached, 64 bytes between linker workspace and inspection buffers. */
#define SCRATCH (INSPECTION_WORKSPACE_BASE-64u)
typedef char scratch_check[(SCRATCH==0x01201fc0u && DIFFERENCE_SPAN==32)?1:-1];
static void lamps(unsigned bits){IOWR_32DIRECT(DIFFERENCE_BASE,28,bits);}
static void fail_stop(void){
 NIOS2_WRITE_STATUS(0);
 lamps(3);
 for(;;){}
}
static void boot_check(void){
 uint32_t start=cycles(),i,pattern=0x55aa55aau;
 lamps(1);
 /* Controller power-up takes 10000 clocks plus refresh. Allow 1 ms. */
 while(start-cycles()<50000u){}
 do {
  for(i=0;i<64;i+=4) IOWR_32DIRECT(SCRATCH,i,pattern^i);
  for(i=0;i<64;i+=4) if((uint32_t)IORD_32DIRECT(SCRATCH,i)!=(pattern^i)) fail_stop();
  pattern=~pattern;
 } while(pattern!=0x55aa55aau);
 lamps(2);
}
int main(void){
 uint32_t beat,lights=2;
 integration_io io;uint32_t started,delta;stage6a_rx_batch batch;
 NIOS2_WRITE_IENABLE(0);NIOS2_WRITE_STATUS(0);
 IOWR_ALTERA_AVALON_UART_CONTROL(UART_BASE,0);
 IOWR_ALTERA_AVALON_TIMER_CONTROL(TIMER_BASE,8);IOWR_ALTERA_AVALON_TIMER_PERIODL(TIMER_BASE,65535);IOWR_ALTERA_AVALON_TIMER_PERIODH(TIMER_BASE,65535);IOWR_ALTERA_AVALON_TIMER_STATUS(TIMER_BASE,0);IOWR_ALTERA_AVALON_TIMER_CONTROL(TIMER_BASE,6);
 boot_check();
 previous=uart_previous=cycles();memset(&io,0,sizeof(io));io.read_mm=mm_read;io.write_mm=mm_write;io.read_byte=stage03_sdram_read;io.write_byte=stage03_sdram_write;io.ticks=ticks;io.hz=hz;io.pump_uart=service_uart;io.processing=&processing;io.response_observed=response_observed;io.rx_stats=rx_stats;
#ifdef LEGACY_MAILBOX
 io.busy_external=extra_busy;
#endif
 integration_init(&controller,&io,(char *)(uintptr_t)INSPECT_REPORT_BASE,INSPECT_REPORT_CAPACITY);
#ifdef LEGACY_MAILBOX
 dma_stage4_init(&dma_control,&controller.hardware);
 g_stage04_mailbox.schema=0x04000001u;g_stage04_mailbox.leading_image=1;g_stage04_mailbox.timeout_ms=5000;
 g_stage05_mailbox.schema=0x05010001u;g_stage05_mailbox.threshold=32;g_stage05_mailbox.morphology=1;g_stage05_mailbox.timeout_ms=5000;g_stage05_mailbox.min_area=1;g_stage05_mailbox.candidate_address=(uint32_t)(uintptr_t)processing.candidates;g_stage05_mailbox.candidate_stride=sizeof(stage5_candidate);g_stage05_mailbox.candidate_capacity=256;
#endif
 if(phase3b_rx_start(&g_phase3b_rx)) fail_stop();
 beat=cycles();
 for(;;){
  service_uart(0);
  if(g_phase3b_rx.fault) fail_stop(); /* diagnosed fail-stop, no automatic recovery */
  started=cycles();
  if(!tx_pending_tmt){
   stage6a_stream_batch(&g_phase3b_rx,&controller,&batch);
   g_stage06_stats.rx+=batch.rx_records;g_stage06_stats.roe+=batch.roe;g_stage06_stats.fe+=batch.fe;
   g_stage06_stats.pe+=batch.pe;g_stage06_stats.brk+=batch.brk;g_stage06_stats.toe+=batch.toe;
   if(batch.decoded){g_stage06_stats.frames++;if(controller.tx_position<controller.tx_size||tx_pending_tmt)g_stage06_stats.tx_busy++;}
   delta=started-cycles();if(delta>g_stage6a_debug.max_rx_batch_cycles)g_stage6a_debug.max_rx_batch_cycles=delta;
  }
  started=cycles();integration_poll(&controller);delta=started-cycles();if(delta>g_stage06_stats.max_handler_cycles)g_stage06_stats.max_handler_cycles=delta;
  service_uart(0);
#ifdef LEGACY_MAILBOX
  debug_step();
#endif
  local_step(&controller,ticks(0),tx_pending_tmt || g_phase3b_rx.head!=g_phase3b_rx.tail);
  debug_summary();
  started=cycles();
  if(beat-started>=25000000u){
   beat=started;
   lights^=2;
  }
  lamps(lights|local_led(ms));
 }
}
