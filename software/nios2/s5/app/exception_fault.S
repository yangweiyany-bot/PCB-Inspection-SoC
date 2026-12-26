/* HAL alone owns .exceptions.entry and the IRQ return/eret path. */
    .set noat
    .globl alt_exception
    .section .exceptions.notirq.user, "ax"
    .global phase3b_nonirq_fault
    .type phase3b_nonirq_fault, @function
phase3b_nonirq_fault:
    movia et, g_exception_ea
    stw ea, 0(et)
    movia et, g_exception_estatus
    rdctl ea, estatus
    stw ea, 0(et)
    movia et, g_exception_seen
    movi ea, 1
    stw ea, 0(et)
    .global phase3b_nonirq_halt
phase3b_nonirq_halt:
    br phase3b_nonirq_halt
