/* On-chip ring, HAL IRQ path, 4KiB main stack and 1KiB exception stack. */
__alt_heap_limit = end;
ASSERT(__alt_stack_pointer - end >= 4096, "STAGE6A: less than 4KiB main stack reserve")
ASSERT(__alt_exception_stack_pointer - __alt_exception_stack_limit == 1024, "STAGE6A: exception stack must be 1KiB")
ASSERT(__alt_stack_pointer <= __alt_exception_stack_limit, "STAGE6A: stacks overlap")
ASSERT(g_phase3b_rx >= 0x20 && g_phase3b_rx + 2132 <= end, "STAGE6A: ring must be on chip")
ASSERT(ADDR(.stage6a_workspace) == 0x01200000 && SIZEOF(.stage6a_workspace) <= 0x2000, "STAGE6A: workspace overlap")
/* Current CPU instruction master cannot fetch SDRAM. Keep report code in RAM. */
ASSERT(ADDR(.text) >= 0x20 && ADDR(.text) + SIZEOF(.text) <= 0x7c00, "FIX1: text outside executable RAM")
ASSERT(inspection_report_json >= 0x20 && inspection_report_json < 0x7c00, "FIX1: report code unreachable by instruction master")
ASSERT(inspection_state_name >= 0x20 && inspection_state_name < 0x7c00, "FIX1: state-name code unreachable")
ASSERT(inspection_error_name >= 0x20 && inspection_error_name < 0x7c00, "FIX1: error-name code unreachable")
