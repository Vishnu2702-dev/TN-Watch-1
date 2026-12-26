#ifndef TNW_TYPES_H
#define TNW_TYPES_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* TN-Watch-1 RTOS mission-layer common types.
 *
 * This is development-scope, hardware-independent code.  It defines logical
 * status codes and fixed-width data types only; it is not an ICD wire format
 * and does not establish any KRYTEN-M3+, Dragonfly, sensor, payload or EPS
 * hardware limit. */
typedef uint64_t tnw_time_t;

typedef enum {
    TNW_OK = 0,
    TNW_ERR_INVALID,
    TNW_ERR_STATE,
    TNW_ERR_STALE,
    TNW_ERR_RANGE,
    TNW_ERR_BUSY,
    TNW_ERR_FULL,
    TNW_ERR_DENIED,
    TNW_ERR_CORRUPT,
    TNW_ERR_UNSUPPORTED
} tnw_status;

#endif
