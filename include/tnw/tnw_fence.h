#ifndef TNW_FENCE_H
#define TNW_FENCE_H
#include "tnw/tnw_types.h"

/* Dual-OBC fencing and peer-checkpoint validation (development model).
 *
 * Hardware authority is external to the OBCs: an arbiter owns mutually
 * exclusive enable lines and a persistent monotonic epoch.  This module never
 * grants itself authority.  It only samples the arbiter/readback interface and
 * fails closed (latches a fault) on ambiguity, missing readback, arbiter fault
 * or epoch regression.  No KRYTEN-M3+/Dragonfly arbiter, wiring, persistent
 * epoch store or isolation path is present in this development programme. */

#define TNW_FW_DIGEST_BYTES 16u
#define TNW_CHECKPOINT_VERSION 1u
#define TNW_CHECKPOINT_ENCODED_SIZE 64u

typedef enum { TNW_OBC_A = 0, TNW_OBC_B = 1 } tnw_obc_id;

typedef struct {
    bool self_enable;        /* arbiter enable line observed for local OBC */
    bool peer_enable;        /* arbiter enable line observed for peer OBC */
    bool readback_ok;        /* both enable lines read back as commanded */
    bool arbiter_fault;      /* arbiter reports internal/clock/power fault */
    uint32_t epoch;          /* persistent authority epoch from arbiter */
} tnw_arbiter_sample;

typedef struct {
    uint32_t epoch;
    uint32_t mode;
    uint64_t cmd_high_water;
    uint64_t checkpoint_seq;
    uint64_t capture_time;
    uint8_t config_digest[TNW_FW_DIGEST_BYTES];
    uint32_t health_flags;
} tnw_checkpoint;

typedef struct {
    uint32_t expected_epoch;
    uint8_t config_digest[TNW_FW_DIGEST_BYTES];
    uint64_t now;
    uint64_t max_age;
    uint32_t required_health_mask;
} tnw_peer_policy;

#define TNW_FENCE_FAULT_AMBIGUOUS UINT32_C(0x00000001)
#define TNW_FENCE_FAULT_READBACK UINT32_C(0x00000002)
#define TNW_FENCE_FAULT_ARBITER UINT32_C(0x00000004)
#define TNW_FENCE_FAULT_EPOCH UINT32_C(0x00000008)

typedef struct {
    tnw_obc_id self;
    bool configured;
    bool have_sample;
    tnw_arbiter_sample sample;
    bool grant_held;
    uint32_t max_epoch;
    uint32_t fault_latched;

    /* Last accepted peer checkpoint baseline for replay checks.  The baseline
     * survives a later rejected/stale message; peer_valid reflects only the
     * most recent acceptance decision. */
    bool have_peer_baseline;
    bool peer_valid;
    uint32_t peer_epoch;
    uint64_t peer_checkpoint_seq;
    uint64_t peer_cmd_high_water;
    uint32_t peer_health_flags;
} tnw_fence_ctx;

tnw_status tnw_fence_init(tnw_fence_ctx *ctx, tnw_obc_id self);
tnw_status tnw_fence_update(tnw_fence_ctx *ctx, const tnw_arbiter_sample *sample);
bool tnw_fence_authority(const tnw_fence_ctx *ctx);
uint32_t tnw_fence_faults(const tnw_fence_ctx *ctx);
uint32_t tnw_fence_epoch(const tnw_fence_ctx *ctx);

tnw_status tnw_checkpoint_encode(const tnw_checkpoint *checkpoint,
                                 uint8_t out[TNW_CHECKPOINT_ENCODED_SIZE]);
tnw_status tnw_checkpoint_decode(const uint8_t in[TNW_CHECKPOINT_ENCODED_SIZE],
                                 tnw_checkpoint *out);
tnw_status tnw_checkpoint_validate(const tnw_checkpoint *checkpoint,
                                   const tnw_peer_policy *policy);
tnw_status tnw_fence_accept_peer(tnw_fence_ctx *ctx, const tnw_checkpoint *checkpoint,
                                 const tnw_peer_policy *policy);
bool tnw_fence_peer_valid(const tnw_fence_ctx *ctx);

#endif
