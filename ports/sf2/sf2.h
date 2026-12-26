#ifndef TNW_SF2_H
#define TNW_SF2_H

#include <stdbool.h>
#include <stdint.h>

/* QEMU `emcraft-sf2` (SmartFusion2 SOM, M2S010) emulator register map.
 *
 * These addresses describe the QEMU machine model only.  They are NOT a
 * KRYTEN-M3+ flight board memory map and must never be used as target or
 * flight evidence.  Refer to ports/sf2/README.md for the verified scope. */

#define SF2_ENVM_BASE UINT32_C(0x00000000)
#define SF2_ESRAM_BASE UINT32_C(0x20000000)
#define SF2_UART0_BASE UINT32_C(0x40000000)

/* QEMU emcraft-sf2 models a memory-mapped 16550-style UART (serial-mm,
 * register shift 2) at 0x40000000. */
#define SF2_UART_DATA (*(volatile uint32_t *)(SF2_UART0_BASE + UINT32_C(0x00)))
#define SF2_UART_LSR (*(volatile uint32_t *)(SF2_UART0_BASE + UINT32_C(0x14)))
#define SF2_UART_LSR_THRE UINT32_C(0x20)

/* ARMv7-M system control space (architectural, not board specific). */
#define SF2_SYST_CSR (*(volatile uint32_t *)UINT32_C(0xE000E010))
#define SF2_SYST_RVR (*(volatile uint32_t *)UINT32_C(0xE000E014))
#define SF2_SYST_CVR (*(volatile uint32_t *)UINT32_C(0xE000E018))
#define SF2_SCB_ICSR (*(volatile uint32_t *)UINT32_C(0xE000ED04))
#define SF2_SCB_SHPR3 (*(volatile uint32_t *)UINT32_C(0xE000ED20))
#define SF2_SYST_CSR_ENABLE UINT32_C(0x01)
#define SF2_SYST_CSR_TICKINT UINT32_C(0x02)
#define SF2_SYST_CSR_CLKSOURCE UINT32_C(0x04)

/* Emulated 142 MHz Cortex-M3 clock reported by QEMU.  Used only to derive an
 * uncalibrated emulator tick; not a measured or target timing value. */
#define SF2_EMULATED_CPU_HZ UINT32_C(142000000)

extern volatile uint32_t sf2_systick_irqs;
extern volatile uint32_t sf2_unexpected_irqs;

void sf2_boot_main(void);
void sf2_fatal(const char *message);
void sf2_fault_handler(uint32_t code);
void sf2_unexpected_irq(void);

void sf2_console_putc(char c);
void sf2_console_puts(const char *s);
void sf2_console_hex32(uint32_t value);
void sf2_console_u32(uint32_t value);
void sf2_console_i64(int64_t value);

/* R-FOS cooperative context switch primitive (context.S). */
void sf2_context_switch(uint32_t **save_sp, uint32_t *const *load_sp);

bool sf2_selftest(void);

#endif
