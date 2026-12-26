#ifndef TNW_COMM_H
#define TNW_COMM_H
#include "tnw/tnw_types.h"

/* Bounded canonical frame validation and receive sequence policy (dev scope).
 *
 * Frames use a fixed little-endian layout with a CRC-32 integrity check.  CRC
 * is error detection only and is NOT cryptographic authentication.  No
 * cryptographic authenticator, key storage, anti-replay persistence or command
 * authorisation is implemented; production policy must set
 * allow_unauth_dev = false and obtain `authenticated` only from a reviewed
 * authenticator (not present in this programme). */

#define TNW_FRAME_VERSION 1u
#define TNW_FRAME_MAX_PAYLOAD 64u
#define TNW_FRAME_HEADER_SIZE 16u
#define TNW_FRAME_CRC_SIZE 4u
#define TNW_FRAME_OVERHEAD (TNW_FRAME_HEADER_SIZE + TNW_FRAME_CRC_SIZE)
#define TNW_FRAME_MAX_ENCODED (TNW_FRAME_OVERHEAD + TNW_FRAME_MAX_PAYLOAD)

typedef enum {
    TNW_FRAME_CMD = 1,
    TNW_FRAME_TELEMETRY = 2,
    TNW_FRAME_EVENT = 3
} tnw_frame_type;

typedef struct {
    uint8_t version;
    uint8_t type;
    uint16_t flags;
    uint32_t sequence;
    uint16_t payload_len;
    uint8_t payload[TNW_FRAME_MAX_PAYLOAD];
} tnw_frame;

typedef struct {
    bool allow_unauth_dev; /* development/diagnostic only; must be false for flight */
} tnw_cmd_policy;

typedef struct {
    bool synced;
    uint32_t last_sequence;
} tnw_rx_ctx;

tnw_status tnw_frame_encode(const tnw_frame *frame, uint8_t *out, size_t out_capacity,
                            size_t *out_length);
tnw_status tnw_frame_decode(const uint8_t *in, size_t in_length, tnw_frame *out);

void tnw_rx_reset(tnw_rx_ctx *ctx);
tnw_status tnw_comm_accept_cmd(tnw_rx_ctx *ctx, const tnw_cmd_policy *policy,
                               const tnw_frame *frame, bool authenticated, tnw_frame *out);

#endif
