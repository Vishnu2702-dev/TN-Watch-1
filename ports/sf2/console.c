#include "sf2.h"

/* Polled 16550-style UART console for the QEMU emcraft-sf2 machine model.
 * No interrupt-driven transmit, DMA, flow control or error recovery. */

void sf2_console_putc(char c) {
    while ((SF2_UART_LSR & SF2_UART_LSR_THRE) == 0u) {
    }
    SF2_UART_DATA = (uint32_t)(unsigned char)c;
}

void sf2_console_puts(const char *s) {
    if (!s) {
        return;
    }
    while (*s != '\0') {
        sf2_console_putc(*s);
        ++s;
    }
}

void sf2_console_hex32(uint32_t value) {
    static const char digits[] = "0123456789ABCDEF";
    sf2_console_puts("0x");
    for (unsigned shift = 28u;; shift -= 4u) {
        sf2_console_putc(digits[(value >> shift) & 0xFu]);
        if (shift == 0u) {
            break;
        }
    }
}

void sf2_console_u32(uint32_t value) {
    char buffer[11];
    unsigned i = 0u;
    do {
        buffer[i++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value != 0u);
    while (i > 0u) {
        sf2_console_putc(buffer[--i]);
    }
}

void sf2_console_i64(int64_t value) {
    char buffer[21];
    unsigned i = 0u;
    uint64_t magnitude;
    if (value < 0) {
        sf2_console_putc('-');
        magnitude = (uint64_t)(-(value + 1)) + 1u;
    } else {
        magnitude = (uint64_t)value;
    }
    do {
        buffer[i++] = (char)('0' + (unsigned)(magnitude % 10u));
        magnitude /= 10u;
    } while (magnitude != 0u);
    while (i > 0u) {
        sf2_console_putc(buffer[--i]);
    }
}
