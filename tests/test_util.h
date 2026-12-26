#ifndef TNW_TEST_UTIL_H
#define TNW_TEST_UTIL_H
#include <stdbool.h>
#include <stdint.h>

void tnw_test_check(bool ok, const char *expr, const char *file, int line);
void tnw_test_u64(uint64_t actual, uint64_t expected, const char *expr, const char *file, int line);
int tnw_test_summary(const char *name);

#define TNW_CHECK(expr) tnw_test_check(!!(expr), #expr, __FILE__, __LINE__)
#define TNW_CHECK_U64(actual, expected)                                                          \
    tnw_test_u64((uint64_t)(actual), (uint64_t)(expected), #actual, __FILE__, __LINE__)

#endif
