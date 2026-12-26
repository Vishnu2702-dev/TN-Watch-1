#include "sf2.h"

/* QEMU emcraft-sf2 Cortex-M3 board support (emulator development only).
 *
 * This file configures the architectural ARMv7-M SysTick timer and reports
 * exceptions.  It uses the QEMU machine model's UART only through console.c.
 * It is not a KRYTEN-M3+ BSP, does not program a watchdog, clock tree, MPU,
 * cache, DMA, or boot security, and does not feed kernel time from SysTick.
 * Kernel time advances only when the cooperative boot loop calls rf_advance
 * after observing SysTick counter increments. */

volatile uint32_t sf2_systick_irqs;
volatile uint32_t sf2_unexpected_irqs;

#define SF2_SCB_CFSR (*(volatile uint32_t *)UINT32_C(0xE000ED28))
#define SF2_SCB_HFSR (*(volatile uint32_t *)UINT32_C(0xE000ED2C))

void SysTick_Handler(void) {
    sf2_systick_irqs++;
}

void sf2_unexpected_irq(void) {
    sf2_unexpected_irqs++;
}

void sf2_fault_handler(uint32_t code) {
    sf2_console_puts("\n[FAULT] cortex-m exception code=");
    sf2_console_u32(code);
    sf2_console_puts(" icsr=");
    sf2_console_hex32(SF2_SCB_ICSR);
    sf2_console_puts(" cfsr=");
    sf2_console_hex32(SF2_SCB_CFSR);
    sf2_console_puts(" hfsr=");
    sf2_console_hex32(SF2_SCB_HFSR);
    sf2_console_puts("\n");
    for (;;) {
        __asm__ volatile("nop");
    }
}

void sf2_fatal(const char *message) {
    sf2_console_puts("\n[FATAL] ");
    sf2_console_puts(message);
    sf2_console_puts("\n");
    for (;;) {
        __asm__ volatile("nop");
    }
}

static void systick_start(uint32_t reload_value) {
    SF2_SYST_CSR = 0u;
    SF2_SYST_RVR = reload_value - 1u;
    SF2_SYST_CVR = 0u;
    SF2_SYST_CSR = SF2_SYST_CSR_ENABLE | SF2_SYST_CSR_TICKINT | SF2_SYST_CSR_CLKSOURCE;
}

void sf2_boot_main(void) {
    /* Uncalibrated emulator convenience: reload derived from the QEMU model's
     * reported 142 MHz clock for a nominal ~1 ms tick.  Not a timing claim. */
    systick_start(SF2_EMULATED_CPU_HZ / UINT32_C(1000));

    sf2_console_puts("\nTN-Watch-1 Cortex-M3 SmartFusion2/QEMU development boot\n");
    sf2_console_puts("scope: QEMU emcraft-sf2 emulator model only; NOT KRYTEN-M3+ hardware; NOT flight\n");
    sf2_console_puts("kernel: controlled R-FOS 0.2.0 cooperative core reused in place (unmodified)\n");
    sf2_console_puts("port: cooperative context switch; SysTick is counted only, never pre-empts tasks\n");
    sf2_console_puts("mission: caller-configured policy/FDIR development model without flight thresholds\n");

    (void)sf2_selftest();

    for (;;) {
        __asm__ volatile("nop");
    }
}
