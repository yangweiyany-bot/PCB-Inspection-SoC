#include "uart_rx_ring.h"
#include "phase3b_platform.h"

int phase3b_rx_start(phase3b_uart_rx *rx)
{
 phase3b_cpu_mask();
 phase3b_control_write(0);
 phase3b_rx_init(rx);
 rx->startup_state = 1; /* buffer and context ready; source and PIE masked */
#if PHASE3B_RX_IRQ
 rx->registration_result = phase3b_register(phase3b_uart_rx_isr, rx);
 if (rx->registration_result != 0) {
  rx->fault = PHASE3B_FAULT_REGISTER;
  return -1; /* no peripheral or global enable on failure */
 }
 rx->startup_state = 2; /* IENABLE bit2 enabled by HAL, PIE still zero */
 phase3b_control_write(PHASE3B_RX_IRQ_MASK);
 rx->startup_state = 3; /* pending byte/error is deliberately left for ISR */
 phase3b_cpu_enable();
#else
 rx->registration_result = 0;
 rx->startup_state = 3; /* polling alternative keeps source and PIE off */
#endif
 return 0;
}
