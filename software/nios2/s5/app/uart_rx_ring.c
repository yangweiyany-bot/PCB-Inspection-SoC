#include "uart_rx_ring.h"
#include "phase3b_platform.h"

#ifdef _MSC_VER
#include <intrin.h>
#define RX_BARRIER() _ReadWriteBarrier()
#define RX_INLINE static __forceinline
#else
#define RX_BARRIER() __asm__ volatile ("" ::: "memory")
#define RX_INLINE static __inline__ __attribute__((always_inline))
#endif

typedef char ring_size_check[sizeof(phase3b_uart_rx)==2132?1:-1];
phase3b_uart_rx g_phase3b_rx;

void phase3b_rx_init(phase3b_uart_rx *rx)
{
 /* Initialization is not a runtime reset/recovery mechanism. */
 rx->head = 0; rx->tail = 0;
 rx->rx_reads = rx->ring_enqueued = rx->ring_consumed = rx->ring_drop = 0;
 rx->dropped_rx_bytes = rx->ring_high_water = rx->stream_gaps = 0;
 rx->ring_capacity = PHASE3B_RING_CAPACITY;
 rx->roe = rx->fe = rx->pe = rx->brk = rx->toe = 0;
 rx->isr_calls = rx->budget_exhaustions = rx->gap_pending = 0;
 rx->fault = rx->startup_state = 0;
 rx->registration_result = -1;
}

uint32_t phase3b_ring_occupancy(const phase3b_uart_rx *rx)
{
 /* main owns tail, so tail cannot change while this function runs; an ISR
  * may advance head. The returned value was current at this head load. */
 uint32_t tail = rx->tail;
 RX_BARRIER();
 return (uint32_t)(rx->head - tail);
}

void phase3b_rx_get_stats(const phase3b_uart_rx *rx, phase3b_rx_stats *out)
{
 out->tail = rx->tail;
 RX_BARRIER();
 out->head = rx->head;
 out->ring_occupancy = (uint32_t)(out->head - out->tail);
 out->rx_reads = rx->rx_reads;
 out->ring_enqueued = rx->ring_enqueued; out->ring_consumed = rx->ring_consumed;
 out->ring_drop = rx->ring_drop; out->dropped_rx_bytes = rx->dropped_rx_bytes;
 out->ring_high_water = rx->ring_high_water; out->ring_capacity = rx->ring_capacity;
 out->stream_gaps = rx->stream_gaps;
 out->roe = rx->roe; out->fe = rx->fe; out->pe = rx->pe; out->brk = rx->brk; out->toe = rx->toe;
 out->isr_calls = rx->isr_calls; out->budget_exhaustions = rx->budget_exhaustions;
 out->gap_pending = rx->gap_pending; out->fault = rx->fault;
}

int phase3b_ring_take(phase3b_uart_rx *rx, phase3b_rx_record *record)
{
 uint32_t tail = rx->tail;
 uint32_t head = rx->head;
 if (tail == head) return 0;
 RX_BARRIER(); /* acquire the slot after observing producer publication */
 uint16_t entry=rx->records[tail & PHASE3B_RING_MASK];
 record->data=(uint8_t)entry;
 record->status=(uint8_t)(entry>>8);
 record->flags=(record->status&64u)?PHASE3B_GAP_BEFORE:0;
 record->status &= PHASE3B_UART_RRDY|PHASE3B_UART_ERRORS;
 if(record->status&PHASE3B_UART_RX_ERRORS)record->flags|=PHASE3B_RX_ERROR;
 else if(record->status&PHASE3B_UART_RRDY)record->flags|=PHASE3B_DATA_VALID;
 record->reserved=0;
#ifdef PHASE3B_TEST_PREEMPT
 phase3b_test_before_tail_release(); /* host-only simulated ISR interruption */
#endif
 RX_BARRIER(); /* producer cannot reuse the slot until this copy is done */
 rx->tail = tail + 1u;
 rx->ring_consumed++;
 return 1;
}

RX_INLINE void publish(phase3b_uart_rx *rx, uint8_t data, uint8_t status)
{
 uint32_t head = rx->head;
 uint32_t tail = rx->tail;
 uint32_t used = (uint32_t)(head - tail);

 if (used >= PHASE3B_RING_CAPACITY) {
  rx->ring_drop++;
  if (status & PHASE3B_UART_RRDY) rx->dropped_rx_bytes++;
  rx->gap_pending = 1;
  return; /* full alone NEVER masks the UART source */
 }
 rx->records[head & PHASE3B_RING_MASK] = data |
    (((status & (PHASE3B_UART_RRDY|PHASE3B_UART_ERRORS)) | (rx->gap_pending?64u:0))<<8);
 RX_BARRIER();
 rx->head = head + 1u;
 rx->ring_enqueued++;
 rx->gap_pending = 0;
 if (used + 1u > rx->ring_high_water) rx->ring_high_water = used + 1u;
}

RX_INLINE void capture(phase3b_uart_rx *rx)
{
 unsigned budget;
 for (budget = 0; budget < PHASE3B_ISR_BUDGET; ++budget) {
  uint32_t status = phase3b_status_read();
  uint32_t data = 0;
  if (!(status & (PHASE3B_UART_RRDY | PHASE3B_UART_ERRORS))) return;
  if (status & PHASE3B_UART_RRDY) {
   data = phase3b_rxdata_read(); /* sole RXDATA access, including when full */
   rx->rx_reads++;
  }
  /* Sticky-bit software observations, never exact hardware/lost-byte counts. */
  if (status & 8u) rx->roe++;
  if (status & 2u) rx->fe++;
  if (status & 1u) rx->pe++;
  if (status & 4u) rx->brk++;
  if (status & 16u) rx->toe++;
  if (status & PHASE3B_UART_ERRORS) phase3b_status_clear();
  publish(rx, (uint8_t)data, (uint8_t)status);
 }
 if (phase3b_status_read() & (PHASE3B_UART_RRDY | PHASE3B_UART_ERRORS)) {
  rx->budget_exhaustions++;
  rx->fault = PHASE3B_FAULT_BUDGET;
  phase3b_control_write(0); /* independent stuck/overload fail-stop, no auto retry */
 }
}

#if PHASE3B_RX_IRQ
void phase3b_uart_rx_isr(void *context)
{
 phase3b_uart_rx *rx = (phase3b_uart_rx *)context;
 rx->isr_calls++;
 if (rx->fault) { phase3b_control_write(0); return; }
 capture(rx);
}
#else
void phase3b_uart_rx_poll(phase3b_uart_rx *rx)
{
 if (!rx->fault) capture(rx);
}
#endif
