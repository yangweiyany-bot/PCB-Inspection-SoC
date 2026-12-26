#ifndef PHASE3B_UART_RX_RING_H
#define PHASE3B_UART_RX_RING_H
#include <stdint.h>
#include <stddef.h>

#if !defined(PHASE3B_RX_IRQ) || !defined(PHASE3B_RX_POLL)
#error Both_receive_mode_selectors_must_be_explicit
#elif ((PHASE3B_RX_IRQ != 0) && (PHASE3B_RX_IRQ != 1)) || ((PHASE3B_RX_POLL != 0) && (PHASE3B_RX_POLL != 1))
#error Receive_mode_selectors_must_be_boolean
#elif (PHASE3B_RX_IRQ + PHASE3B_RX_POLL) != 1
#error Exactly_one_UART_RX_owner_required
#endif

#define PHASE3B_RING_CAPACITY 1024u
#define PHASE3B_RING_MASK (PHASE3B_RING_CAPACITY - 1u)
#define PHASE3B_ISR_BUDGET 16u
#define PHASE3B_MAIN_BATCH 32u
#define PHASE3B_UART_RRDY 0x80u
#define PHASE3B_UART_RX_ERRORS 0x0fu
#define PHASE3B_UART_ERRORS 0x1fu
#define PHASE3B_RX_IRQ_MASK 0x8fu
#define PHASE3B_DATA_VALID 1u
#define PHASE3B_GAP_BEFORE 2u
#define PHASE3B_RX_ERROR 4u
#define PHASE3B_FAULT_REGISTER 1u
#define PHASE3B_FAULT_BUDGET 2u

typedef struct { uint8_t data, status, flags, reserved; } phase3b_rx_record;
typedef struct {
 /* Store data and RX bits only. Bit 6 carries the discontinuity marker. */
 volatile uint16_t records[PHASE3B_RING_CAPACITY];
 /* After startup: ISR owns head; main owns tail. Neither changes the other. */
 volatile uint32_t head, tail;
 volatile uint32_t rx_reads, ring_enqueued, ring_consumed, ring_drop;
 volatile uint32_t dropped_rx_bytes, ring_high_water, ring_capacity, stream_gaps;
 volatile uint32_t roe, fe, pe, brk, toe, isr_calls, budget_exhaustions;
 volatile uint32_t gap_pending, fault, startup_state;
 volatile int32_t registration_result;
} phase3b_uart_rx;

/* A main-context snapshot. Occupancy is computed, never a dual-writer counter.
 * Other counters may change between loads; this is not an atomic multi-field
 * snapshot. External debuggers cannot assume their separate reads are atomic. */
typedef struct {
 uint32_t head, tail, rx_reads, ring_enqueued, ring_consumed, ring_drop;
 uint32_t dropped_rx_bytes, ring_high_water, ring_capacity, ring_occupancy;
 uint32_t stream_gaps, roe, fe, pe, brk, toe, isr_calls, budget_exhaustions;
 uint32_t gap_pending, fault;
} phase3b_rx_stats;

typedef char phase3b_record_is_four_bytes[(sizeof(phase3b_rx_record) == 4) ? 1 : -1];
typedef char phase3b_index_is_u32[(sizeof(uint32_t) == 4) ? 1 : -1];
typedef char phase3b_head_is_aligned[(offsetof(phase3b_uart_rx,head) % 4 == 0) ? 1 : -1];
typedef char phase3b_tail_is_aligned[(offsetof(phase3b_uart_rx,tail) % 4 == 0) ? 1 : -1];
typedef char phase3b_capacity_is_power_two[((PHASE3B_RING_CAPACITY & PHASE3B_RING_MASK) == 0 && PHASE3B_RING_CAPACITY < 0x80000000u) ? 1 : -1];

extern phase3b_uart_rx g_phase3b_rx;
void phase3b_rx_init(phase3b_uart_rx *rx); /* once, with CPU/source masked */
int phase3b_rx_start(phase3b_uart_rx *rx);
int phase3b_ring_take(phase3b_uart_rx *rx, phase3b_rx_record *record); /* main only */
uint32_t phase3b_ring_occupancy(const phase3b_uart_rx *rx); /* main only */
void phase3b_rx_get_stats(const phase3b_uart_rx *rx, phase3b_rx_stats *out); /* main only */
#if PHASE3B_RX_IRQ
void phase3b_uart_rx_isr(void *context);
#else
void phase3b_uart_rx_poll(phase3b_uart_rx *rx);
#endif
#endif
