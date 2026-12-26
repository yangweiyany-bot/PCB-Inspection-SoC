#ifndef PHASE3B_PLATFORM_H
#define PHASE3B_PLATFORM_H
#include "uart_rx_ring.h"
#ifdef PHASE3B_HOST_TEST
uint32_t phase3b_status_read(void);
uint32_t phase3b_rxdata_read(void);
void phase3b_status_clear(void);
void phase3b_control_write(uint32_t value);
void phase3b_cpu_mask(void);
void phase3b_cpu_enable(void);
int phase3b_register(void (*handler)(void *), void *context);
#ifdef PHASE3B_TEST_PREEMPT
void phase3b_test_before_tail_release(void);
#endif
#else
#include "system.h"
#include "nios2.h"
#include "io.h"
#include "sys/alt_irq.h"
#include "altera_avalon_uart_regs.h"
#if !defined(ALT_USE_SMALL_DRIVERS) || !defined(ALT_USE_DIRECT_DRIVERS)
#error Phase3B_requires_small_direct_drivers_without_HAL_UART_FD_reader
#endif
#if UART_BASE != 0x8000 || UART_IRQ != 2 || UART_IRQ_INTERRUPT_CONTROLLER_ID != 0
#error Phase3B_requires_verified_stage5_UART_mapping
#endif
#if ALT_CPU_FREQ != 50000000 || UART_BAUD != 115200 || UART_DATA_BITS != 8 || UART_STOP_BITS != 1 || UART_PARITY != 'N' || UART_USE_CTS_RTS != 0
#error Phase3B_requires_verified_stage5_UART_configuration
#endif
static __inline__ __attribute__((always_inline)) uint32_t phase3b_status_read(void)
{ return IORD_ALTERA_AVALON_UART_STATUS(UART_BASE); }
/* Called only by the selected receive service, never by main or startup. */
static __inline__ __attribute__((always_inline)) uint32_t phase3b_rxdata_read(void)
{ return IORD_ALTERA_AVALON_UART_RXDATA(UART_BASE); }
static __inline__ __attribute__((always_inline)) void phase3b_status_clear(void)
{ IOWR_ALTERA_AVALON_UART_STATUS(UART_BASE, 0); }
static __inline__ __attribute__((always_inline)) void phase3b_control_write(uint32_t value)
{ IOWR_ALTERA_AVALON_UART_CONTROL(UART_BASE, value); }
static __inline__ __attribute__((always_inline)) void phase3b_cpu_mask(void)
{ (void)alt_irq_disable_all(); NIOS2_WRITE_IENABLE(0); }
static __inline__ __attribute__((always_inline)) void phase3b_cpu_enable(void)
{ alt_irq_cpu_enable_interrupts(); }
static __inline__ __attribute__((always_inline)) int phase3b_register(void (*handler)(void *), void *context)
{ return alt_ic_isr_register(UART_IRQ_INTERRUPT_CONTROLLER_ID, UART_IRQ, handler, context, 0); }
#endif
#endif
