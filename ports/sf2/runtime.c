#include <stddef.h>

/* Minimal freestanding memory helpers for the bare-metal SmartFusion2/QEMU
 * image.  The controlled R-FOS core and mission modules use struct assignment
 * and loops that the compiler may lower to these functions.  They perform no
 * bounds checking beyond the caller-supplied sizes and are not a safety
 * mechanism. */

void *memcpy(void *dst, const void *src, size_t count) {
    unsigned char *out = dst;
    const unsigned char *in = src;
    while (count-- > 0u) {
        *out++ = *in++;
    }
    return dst;
}

void *memset(void *dst, int value, size_t count) {
    unsigned char *out = dst;
    while (count-- > 0u) {
        *out++ = (unsigned char)value;
    }
    return dst;
}

void *memmove(void *dst, const void *src, size_t count) {
    unsigned char *out = dst;
    const unsigned char *in = src;
    if (out == in || count == 0u) {
        return dst;
    }
    if (out < in) {
        for (size_t i = 0u; i < count; ++i) {
            out[i] = in[i];
        }
    } else {
        for (size_t i = count; i > 0u; --i) {
            out[i - 1u] = in[i - 1u];
        }
    }
    return dst;
}

int memcmp(const void *lhs, const void *rhs, size_t count) {
    const unsigned char *a = lhs;
    const unsigned char *b = rhs;
    for (size_t i = 0u; i < count; ++i) {
        if (a[i] != b[i]) {
            return (int)a[i] - (int)b[i];
        }
    }
    return 0;
}
