/*
 * fault.c - HardFault handler that reports what went wrong on the console
 *
 * Without it a fault ends silently in the default handler. With it the serial
 * console shows the program counter of the failing instruction and the fault
 * status bits, which is usually enough to find the cause from the map file.
 *
 * The handler replaces the weak HardFault_Handler of the FSP start-up code.
 * The other fault exceptions (MemManage, BusFault, UsageFault) are not enabled
 * separately, so they all arrive here.
 */
#include "hal_data.h"

#include "board/board.h"
#include "board/console.h"
#include "util/fmt.h"

void HardFault_Handler(void);
void board_fault_report(const uint32_t * p_frame, uint32_t exc_return);

/* Entry stub. It runs without a stack frame of its own (naked) because the stack itself may be the problem.
 *   r0 = address of the register frame the CPU pushed when the fault hit (or 0, see below)
 *   r1 = EXC_RETURN value
 * If less than 512 bytes are left above the stack limit the frame cannot be trusted and the C code below
 * would overflow the stack again. In that case the main stack pointer is reloaded from the vector table. */
__attribute__((naked)) void HardFault_Handler (void)
{
    __asm volatile (
        "    mrs   r0, msp            \n"
        "    tst   lr, #4             \n" /* EXC_RETURN bit 2 set: the process stack was in use */
        "    beq   1f                 \n"
        "    mrs   r0, psp            \n"
        "1:                           \n"
        "    mov   r1, lr             \n"
        "    mrs   r2, msplim         \n"
        "    mrs   r3, msp            \n"
        "    subs  r3, r3, r2         \n"
        "    cmp   r3, #512           \n"
        "    bhs   2f                 \n"
        "    movs  r0, #0             \n"
        "    ldr   r3, =0xE000ED08    \n" /* SCB->VTOR */
        "    ldr   r3, [r3]           \n"
        "    ldr   r3, [r3]           \n" /* first vector table entry = initial stack pointer */
        "    msr   msp, r3            \n"
        "2:                           \n"
        "    b     board_fault_report \n"
        "    .ltorg                   \n"
        );
}

static void report_line (const char * format, ...) FMT_PRINTF_LIKE(1, 2);

static void report_line (const char * format, ...)
{
    static char line[96];
    va_list     ap;

    va_start(ap, format);
    (void) fmt_vsnprintf(line, sizeof(line), format, ap);
    va_end(ap);
    console_panic_puts(line);
}

void board_fault_report (const uint32_t * p_frame, uint32_t exc_return)
{
    uint32_t cfsr = SCB->CFSR;
    uint32_t hfsr = SCB->HFSR;

    report_line("\n\n*** HARD FAULT ***\n");
    report_line("CFSR 0x%08x  HFSR 0x%08x  EXC_RETURN 0x%08x\n", (unsigned) cfsr, (unsigned) hfsr,
                (unsigned) exc_return);

    if (0U != (cfsr & SCB_CFSR_MMARVALID_Msk))
    {
        report_line("memory access violation at address 0x%08x\n", (unsigned) SCB->MMFAR);
    }

    if (0U != (cfsr & SCB_CFSR_BFARVALID_Msk))
    {
        report_line("bus error at address 0x%08x\n", (unsigned) SCB->BFAR);
    }

    if (0U != (cfsr & SCB_CFSR_STKOF_Msk))
    {
        report_line("stack overflow (increase the main stack size in the BSP properties)\n");
    }

    if (0U != (cfsr & SCB_CFSR_DIVBYZERO_Msk))
    {
        report_line("division by zero\n");
    }

    if (0U != (cfsr & (SCB_CFSR_UNDEFINSTR_Msk | SCB_CFSR_INVSTATE_Msk | SCB_CFSR_INVPC_Msk)))
    {
        report_line("invalid instruction or branch to a bad address\n");
    }

    if (NULL != p_frame)
    {
        report_line("pc   0x%08x  lr   0x%08x  xpsr 0x%08x\n", (unsigned) p_frame[6], (unsigned) p_frame[5],
                    (unsigned) p_frame[7]);
        report_line("r0   0x%08x  r1   0x%08x  r2   0x%08x\n", (unsigned) p_frame[0], (unsigned) p_frame[1],
                    (unsigned) p_frame[2]);
        report_line("r3   0x%08x  r12  0x%08x\n", (unsigned) p_frame[3], (unsigned) p_frame[4]);
        report_line("Look up pc in the .map file or in the debugger to find the function.\n");
    }
    else
    {
        report_line("The main stack was exhausted, so no register frame is available.\n");
    }

    board_led(BOARD_LED_BLUE, false);
    board_led(BOARD_LED_GREEN, false);

    /* Slow red blink: a fault was reported. */
    while (1)
    {
        board_led_toggle(BOARD_LED_RED);
        R_BSP_SoftwareDelay(500U, BSP_DELAY_UNITS_MILLISECONDS);
    }
}
