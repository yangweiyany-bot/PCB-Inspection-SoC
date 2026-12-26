/* Cooperative local owner. Fixed 00041000 profile, no protocol impersonation. */
#include "local.h"
#include "image_stage5.h"
#include "slot_crc.h"
#include <string.h>
#define SPI (HW_DT_BASE+16u)
#define CHUNK 256u
enum { WAIT_KEY, HEADER, LOAD, RESCAN, RUN, DONE, FAILED };
typedef struct {
 uint32_t start_ms,total_ms,flash[2],write_crc[2],rescan[2],edge[8],meta;
 uint32_t phase,index,offset,crc,expected[2],count,raw,finished;
} local_record;
volatile local_record g_local;
/* 0..10=DMA word13 bank, 11..13=pixels/accepted/responses, 14=S5 accepted,
   15..16=stream CRC, 17=nonempty collection, 18=timer pair,
   19..20=scheduled/start and first terminal poll stamps, 21=CCL pixels */
volatile uint32_t perf8_data[22];
#define L g_local
void c1_stamp(unsigned n){
 if(L.phase==RUN && !L.edge[n]) L.edge[n]=cycles();
}
static int fetch(integration_controller *c,unsigned sel,uint8_t *p,unsigned n){
 integration_io *io=&c->io;
 for(unsigned i=0;i<=n;i++){
  if(!i&&!sel)continue;
  io->write_mm(io->context,i?SPI+4:SPI,sel);
  unsigned retry=1024;
  uint32_t r;
  do{
   r=io->read_mm(io->context,SPI);
   if(!--retry)return -1;
  }while(r&256);
  if(i)p[i-1]=(uint8_t)r;
 }
 return 0;
}
static void stop(integration_controller *c){c->io.write_mm(c->io.context,SPI,0);}
static int trigger(unsigned down,uint32_t now){
 static unsigned prev,armed;
 static uint32_t since;
 if(prev!=down){prev=down;since=now;}
 if(now-since<30||down!=armed)return 0;
 armed=!down; /* Require stable release before the first and each subsequent press. */
 return down;
}
unsigned local_led(uint32_t now){
 if(L.phase==WAIT_KEY)return 0;
 if(L.phase==FAILED)return 5;
 if(L.phase!=DONE)return 1;
 unsigned t=(now-L.finished)/250u;
 return 4u | ((t%(2*L.count+8)<2*L.count && !(t&1))?8u:0u);
}
/* Local owner only. 0xEDB88320, reflected. CRC8(x) is linear over XOR:
   the contribution from bits 4..7 is the original four-step table. */
static inline __attribute__((always_inline)) uint32_t local_fold(uint32_t c){
 static const uint32_t lo[16]={
  0x00000000u,0x77073096u,0xee0e612cu,0x990951bau,
  0x076dc419u,0x706af48fu,0xe963a535u,0x9e6495a3u,
  0x0edb8832u,0x79dcb8a4u,0xe0d5e91eu,0x97d2d988u,
  0x09b64c2bu,0x7eb17cbdu,0xe7b82d07u,0x90bf1d91u};
 static const uint32_t hi[16]={
  0x00000000u,0x1db71064u,0x3b6e20c8u,0x26d930acu,
  0x76dc4190u,0x6b6b51f4u,0x4db26158u,0x5005713cu,
  0xedb88320u,0xf00f9344u,0xd6d6a3e8u,0xcb61b38cu,
  0x9b64c2b0u,0x86d3d2d4u,0xa00ae278u,0xbdbdf21cu};
 /* Byte offset into hi is bits 4..7 shifted down by two. */
 const uint8_t *base=(const uint8_t *)hi;
 return (c>>8)^lo[c&15u]^*(const uint32_t *)(base+((c>>2)&60u));
}
static inline int local_range(unsigned image,uint32_t offset,unsigned n){
 return image<2 && n && n<=CHUNK && offset<=IMAGE_SLOT_BYTES-n;
}
#ifdef STAGE04_HOST
static void local_half_store(uint32_t a,uint16_t v);
#else
#define local_half_store(a,v) IOWR_16DIRECT((a),0,(v))
#endif
/* Source points at the aligned halfword member of the fetch buffer.
   Odd ranges fall back to the original checked byte access function. */
static inline int local_store(integration_controller *c,unsigned image,uint32_t offset,
                              const uint16_t *src,unsigned n){
 if(!local_range(image,offset,n))return -1;
 uint32_t a=(image?IMAGE_TEST_BASE:IMAGE_GOLDEN_BASE)+offset;
 if((offset|n)&1u){
  const uint8_t *bytes=(const uint8_t *)src;
  for(unsigned j=0;j<n;j++)if(c->io.write_byte(c->io.context,a+j,bytes[j]))return -1;
 }else{
  const uint16_t *end=src+n/2;
  while(src!=end){local_half_store(a,*src);src++;a+=2;}
 }
 return 0;
}
/* One kernel, two disjoint sources. NULL forces volatile SDRAM reads.
   Tiny Nios II has no barrel shifter. Use two table offsets per byte
   and two byte updates per iteration to amortize loop control. */
static __attribute__((noinline)) uint32_t local_pairs(uint32_t crc,
  const uint16_t *src,uint32_t a,unsigned pairs){
 while(pairs--){
  unsigned word;
  if(src){ word=*src++; }
  else{ word=SLOT_HALF(a);a+=2; }
  crc^=word;
  crc=local_fold(crc);
  crc=local_fold(crc);
 }
 return crc;
}
static inline uint32_t local_stream(uint32_t crc,const uint16_t *src,unsigned n){
 crc=local_pairs(crc,src,0,n/2);
 if(n&1u)crc=image_crc_update(crc,((const uint8_t *)src)[n-1]);
 return crc;
}
static inline int local_rescan(unsigned image,uint32_t offset,unsigned n,uint32_t *out){
 if(!local_range(image,offset,n))return -1;
 uint32_t a=(image?IMAGE_TEST_BASE:IMAGE_GOLDEN_BASE)+offset;
 uint32_t crc=*out;
 if(a&1u){crc=image_crc_update(crc,SLOT_BYTE(a));a++;n--;}
 crc=local_pairs(crc,0,a,n/2);
 if(n&1u)crc=image_crc_update(crc,SLOT_BYTE(a+n-1));
 *out=crc;
 return 0;
}
void local_step(integration_controller *c,uint32_t now,int pending){
 union { uint32_t words[CHUNK/4]; uint16_t halves[CHUNK/2]; } block;
 uint32_t *buf=block.words,t,i,id;
 uint8_t *b=(uint8_t*)&block;
 image_slot *slots=c->receiver.slots;
 task_manager *m=&c->manager;
 int hit=trigger((c->io.read_mm(c->io.context,SPI)>>9)&1,now);
 if(!c->local){
  if(!hit||pending||c->locked||c->packet_ready||c->tx_size!=c->tx_position||
     (c->decoder.used && now-c->decoder.last_ms<IMAGE_FRAME_TIMEOUT_MS)||
     m->state!=INS_IDLE||image_stage5_busy(c->io.processing))return;
  for(i=0;i<2;i++)if(slots[i].state==IMG_RECEIVING||
     (slots[i].state==IMG_VALID&&c->generation[i]!=c->consumed[i]))return;
  c->local=c->locked=1;
  memset((void*)&L,0,sizeof L);
  memset((void*)perf8_data,0,sizeof perf8_data);
  t=cycles();perf8_data[18]=t-cycles();
  L.start_ms=now;L.phase=HEADER;
  c->retired=1;
  memset(c->report_buffer,0,sizeof(inspection_report));
  memset(&m->report,0,sizeof m->report);
  memset(c->fingerprint,0,sizeof c->fingerprint);
  c->report_ready=c->report_acknowledged=c->report_error=0;
  c->report_size=c->report_crc=c->report_served=0;
  for(i=0;i<2;i++){slots[i].state=IMG_EMPTY;c->read_coverage[i]=0;}
  return;
 }
 if(L.phase==HEADER){
  t=cycles();
  if(fetch(c,1,b,44))goto error;
  stop(c);
  L.meta=t-cycles();
  /* Pinned header CRC binds magic, version, identity, dimensions, addresses,
     lengths and both expected CRCs. Never derive SPI commands from input. */
  if(buf[10]!=0xab75e579u||image_crc(b,40)!=buf[10])goto error;
  L.expected[0]=buf[6];L.expected[1]=buf[9];
  L.crc=~0u;L.phase=LOAD;
  return;
 }
 i=L.index;
 if(L.phase==LOAD||L.phase==RESCAN){
  uint32_t crc=L.crc;
  uint32_t offset=L.offset;
  if(!c->locked || !local_range(i,offset,CHUNK) || offset%CHUNK)goto error;
  t=cycles();
  if(L.phase==LOAD){
   if(fetch(c,L.offset?0:i+2,b,CHUNK))goto error;
   L.flash[i]+=t-cycles();
   t=cycles();
   if(local_store(c,i,offset,block.halves,CHUNK))goto error;
   uint32_t mark=cycles();
   crc=local_stream(crc,block.halves,CHUNK);
   perf8_data[15+i]+=mark-cycles();
   L.write_crc[i]+=t-cycles();
  }else{
   if(local_rescan(i,offset,CHUNK,&crc))goto error;
   L.rescan[i]+=t-cycles();
  }
  L.crc=crc;L.offset+=CHUNK;
  if(L.offset<IMAGE_SLOT_BYTES)return;
  stop(c);
  if(~crc!=L.expected[i])goto error;
  L.offset=0;L.crc=~0u;
  if(L.phase==LOAD){L.phase=RESCAN;return;}
  slots[i].width=slots[i].height=640;
  slots[i].total=IMAGE_SLOT_BYTES;
  slots[i].expected_crc=slots[i].verified_crc=~crc;
  slots[i].state=IMG_VALID;
  if(!i){L.index=1;L.phase=LOAD;return;}
  perf8_data[19]=cycles();
  inspection_config cfg;
  memset(&cfg,0,sizeof cfg);
  cfg.threshold=32;cfg.morphology=1;cfg.timeout_ticks=5000;
  if(image_receiver_pair(&c->receiver,&cfg.images)||task_manager_create(m,&id))goto error;
  L.phase=RUN;
  if(task_manager_configure(m,&cfg)||task_manager_start(m)){
   if(m->state==INS_CONFIGURING)task_manager_cancel(m);
  }
  return;
 }
 /* integration_poll has already drained the hardware once this iteration. */
 if(task_manager_poll(m)==INS_RUNNING||m->report.cleanup_pending)return;
 if(!perf8_data[20])perf8_data[20]=cycles();
 if(task_manager_finish(m))return;
 if(!m->report.results_valid||m->report.status!=INS_SUCCESS)goto error;
 L.raw=m->report.raw_count;L.count=m->report.defect_count;
 /* Store a self-contained snapshot until the next local run or UART report. */
 inspection_report *saved=(inspection_report *)(void *)c->report_buffer;
 *saved=m->report;
 memcpy(saved+1,m->report.candidate_cache,L.raw*sizeof(stage5_candidate));
 saved->candidate_cache=(void *)(saved+1);
 for(i=0;i<11;i++){
  c->io.write_mm(c->io.context,HW_DMA_BASE+52u,i);
  perf8_data[i]=c->io.read_mm(c->io.context,HW_DMA_BASE+52u);
 }
 for(i=0;i<3;i++)perf8_data[11+i]=c->io.read_mm(c->io.context,HW_DMA_BASE+28u+4*i);
 perf8_data[14]=c->io.read_mm(c->io.context,HW_DT_BASE+12u);
 perf8_data[21]=c->io.read_mm(c->io.context,HW_CCL_BASE+60u);
 L.phase=DONE;
 goto release;
error:
 stop(c);
 L.phase=FAILED;
release:
 slots[0].state=slots[1].state=IMG_EMPTY;
 c->locked=c->local=0;
 L.finished=c->io.ticks(c->io.context);
 L.total_ms=L.finished-L.start_ms;
}
