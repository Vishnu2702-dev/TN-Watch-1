#include "test_util.h"
#include <inttypes.h>
#include <stdio.h>

static unsigned g_checks;
static unsigned g_failures;

void tnw_test_check(bool ok, const char *expr, const char *file, int line) {
    g_checks++;
    if (!ok) {
        g_failures++;
        fprintf(stderr, "FAIL %s:%d: %s\n", file, line, expr);
    }
}

void tnw_test_u64(uint64_t actual, uint64_t expected, const char *expr, const char *file, int line) {
    g_checks++;
    if (actual != expected) {
        g_failures++;
        fprintf(stderr, "FAIL %s:%d: %s: got %" PRIu64 ", expected %" PRIu64 "\n", file, line, expr,
                actual, expected);
    }
}

int tnw_test_summary(const char *name) {
    printf("%s: %u checks, %u failures\n", name, g_checks, g_failures);
    return g_failures == 0u ? 0 : 1;
}
