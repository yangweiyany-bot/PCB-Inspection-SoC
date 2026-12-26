#include "uart_rx_stream.h"
#include <string.h>
/* The packed ISR queue is decoded before this stream interface. */
void stage6a_stream_gap(integration_controller *c){integration_uart_error(c);}
int stage6a_stream_feed(phase3b_uart_rx *rx,integration_controller *c,const phase3b_rx_record *r){
 if(r->flags&PHASE3B_GAP_BEFORE){rx->stream_gaps++;stage6a_stream_gap(c);}
 if((r->status&PHASE3B_UART_RX_ERRORS)||(r->flags&PHASE3B_RX_ERROR)){
  if(!(r->flags&PHASE3B_GAP_BEFORE))integration_uart_error(c);
  return 0;
 }
 if(!(r->flags&PHASE3B_DATA_VALID))return 0;
 integration_receive(c,r->data);
 return c->packet_ready;
}
void stage6a_stream_batch(phase3b_uart_rx *rx,integration_controller *c,stage6a_rx_batch *b){
 phase3b_rx_record r;
 memset(b,0,sizeof(*b));
 /* Never overwrite a decoded request, consume during serialization, or recurse
  * via the report/TX pump. Main calls again after handling the pending frame. */
 if(c->packet_ready||c->serializing||c->tx_position<c->tx_size)return;
 while(b->records<PHASE3B_MAIN_BATCH&&phase3b_ring_take(rx,&r)){
  b->records++;
  if(r.status&PHASE3B_UART_RRDY)b->rx_records++;
  if(r.status&8u)b->roe++;if(r.status&2u)b->fe++;if(r.status&1u)b->pe++;
  if(r.status&4u)b->brk++;if(r.status&16u)b->toe++;
  b->decoded=stage6a_stream_feed(rx,c,&r);
  if(b->decoded)break;
 }
}
