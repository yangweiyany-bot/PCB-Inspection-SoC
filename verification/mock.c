/* Native firmware protocol fixture. Only SDRAM, MMIO, time and UART are fake. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "integration_controller.h"
#include "image_stage5.h"
#include "slot_crc.h"
static integration_controller ctl;
static image_stage5 st;
static uint8_t mem[2][IMAGE_SLOT_BYTES];
static uint32_t regfile[0x8300/4],now;
static char report[65536];
#define REG(b,n) regfile[(b)/4+(n)]
static uint32_t rd(void *p,uint32_t a){return regfile[a/4];}
static void wr(void *p,uint32_t a,uint32_t v){
 regfile[a/4]=v;
 if(a==HW_DMA_BASE && v==1){
  uint32_t n=REG(HW_DMA_BASE,4)*REG(HW_DMA_BASE,5);
  REG(HW_DMA_BASE,1)=REG(HW_CCL_BASE,1)=REG(HW_MORPH_BASE,1)=2;
  REG(HW_DT_BASE,1)=8;
  REG(HW_DMA_BASE,7)=REG(HW_DT_BASE,3)=n;
  REG(HW_DMA_BASE,8)=REG(HW_DMA_BASE,9)=(n+1u)&~1u;
  REG(HW_CCL_BASE,15)=REG(HW_MORPH_BASE,3)=REG(HW_CCL_BASE,2)*REG(HW_CCL_BASE,3);
 }
}
static uint8_t *cell(uint32_t a){
 unsigned i=a>=IMAGE_TEST_BASE;
 assert(image_range_valid(i+1,a,1));
 return mem[i]+(a-(i?IMAGE_TEST_BASE:IMAGE_GOLDEN_BASE));
}
uint8_t test_load_byte(uint32_t a){return *cell(a);}
uint16_t test_load_half(uint32_t a){
 assert(!(a&1));
 return *cell(a) | ((uint16_t)*cell(a+1)<<8);
}
static uint32_t bit_crc(uint8_t *p,unsigned n){
 uint32_t x=0xffffffffu;
 while(n--){
  int b;
  x^=*p++;
  for(b=0;b<8;b++)x=(x>>1)^((x&1)?0xedb88320u:0u);
 }
 return x^0xffffffffu;
}
static void check_crc(void){
 uint32_t a=IMAGE_GOLDEN_BASE,n,i,x;
 assert(pcb8_crc((uint8_t*)"123456789",9)==0xcbf43926u);
 for(i=0;i<IMAGE_SLOT_BYTES;i++)mem[0][i]=(uint8_t)(i*37u+i/61);
 for(i=0;i<2;i++)for(n=1;n<=513;n++){
  assert(!slot_crc(1,a+i,n,&x) && x==bit_crc(mem[0]+i,n));
  assert(!slot_crc(1,a+IMAGE_SLOT_BYTES-n,n,&x));
  assert(x==bit_crc(mem[0]+IMAGE_SLOT_BYTES-n,n));
 }
 assert(!slot_crc(1,a,IMAGE_SLOT_BYTES,&x) && x==bit_crc(mem[0],IMAGE_SLOT_BYTES));
 assert(slot_crc(1,a,0,&x) && slot_crc(1,a+1,IMAGE_SLOT_BYTES,&x));
 assert(slot_crc(2,a,1,&x) && slot_crc(1,a,0xffffffffu,&x));
}
static int get(void *c,uint32_t a,uint8_t *v){*v=*cell(a);return 0;}
static int put(void *c,uint32_t a,uint8_t v){*cell(a)=v;return 0;}
static uint32_t ticks(void *p){return now;}
static uint32_t hz(void *p){return 1000;}
static void stats(uint32_t *v){v[0]=42;}
int main(void){
 integration_io io={0};
 char line[2048];
 check_crc();
 io.rx_stats=stats;
 io.read_mm=rd;io.write_mm=wr;io.read_byte=get;io.write_byte=put;
 io.ticks=ticks;io.hz=hz;io.processing=&st;
 REG(HW_DMA_BASE,11)=LF_HARDWARE_ID;REG(HW_DMA_BASE,12)=640;
 integration_init(&ctl,&io,report,sizeof report);
 while(fgets(line,sizeof line,stdin)){
  unsigned i,x;
  if(line[0]=='!'){mem[0][1]^=1;puts("OK");fflush(stdout);continue;}
  for(i=0;line[i] && line[i]!='\n' && line[i]!='\r';i+=2){
   assert(sscanf(line+i,"%2x",&x)==1);integration_receive(&ctl,x);
  }
  now++;integration_poll(&ctl);
  while(integration_tx_byte(&ctl)>=0){
   printf("%02x",integration_tx_byte(&ctl));integration_tx_consume(&ctl);
  }
  integration_poll(&ctl);puts("");fflush(stdout);
 }
 return 0;
}
