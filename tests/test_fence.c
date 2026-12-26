#include "tnw/tnw_crc32.h"
#include "tnw/tnw_fence.h"
#include "test_util.h"

static void fill_checkpoint(tnw_checkpoint *cp) {
    *cp = (tnw_checkpoint){.epoch = 7u,
                           .mode = 2u,
                           .cmd_high_water = 42u,
                           .checkpoint_seq = 9u,
                           .capture_time = 1000u,
                           .health_flags = UINT32_C(0x5)};
    for (unsigned i = 0; i < TNW_FW_DIGEST_BYTES; ++i) {
        cp->config_digest[i] = (uint8_t)(0xA0u + i);
    }
}

static void peer_policy(tnw_peer_policy *policy) {
    *policy = (tnw_peer_policy){.expected_epoch = 7u,
                               .now = 1050u,
                               .max_age = 100u,
                               .required_health_mask = UINT32_C(0x1)};
    for (unsigned i = 0; i < TNW_FW_DIGEST_BYTES; ++i) {
        policy->config_digest[i] = (uint8_t)(0xA0u + i);
    }
}

int main(void) {
    /* CRC-32/ISO-HDLC standard check value. */
    TNW_CHECK_U64(tnw_crc32("123456789", 9u), UINT32_C(0xCBF43926));

    /* Fence starts with no authority and requires a sampled valid grant. */
    tnw_fence_ctx fence;
    TNW_CHECK_U64(tnw_fence_init(&fence, TNW_OBC_A), TNW_OK);
    TNW_CHECK(!tnw_fence_authority(&fence));
    tnw_arbiter_sample quiet = {.readback_ok = true, .epoch = 1u};
    TNW_CHECK_U64(tnw_fence_update(&fence, &quiet), TNW_OK);
    TNW_CHECK(!tnw_fence_authority(&fence));

    /* Sole local grant with readback confers local authority. */
    tnw_arbiter_sample self = {.self_enable = true, .readback_ok = true, .epoch = 1u};
    TNW_CHECK_U64(tnw_fence_update(&fence, &self), TNW_OK);
    TNW_CHECK(tnw_fence_authority(&fence));
    TNW_CHECK_U64(tnw_fence_epoch(&fence), 1u);

    /* Peer-only grant is observed fail-closed. */
    tnw_arbiter_sample peer = {.peer_enable = true, .readback_ok = true, .epoch = 2u};
    TNW_CHECK_U64(tnw_fence_update(&fence, &peer), TNW_OK);
    TNW_CHECK(!tnw_fence_authority(&fence));
    TNW_CHECK_U64(tnw_fence_epoch(&fence), 2u);

    /* Epoch regression latches a permanent fault. */
    tnw_arbiter_sample regressed = {.self_enable = true, .readback_ok = true, .epoch = 1u};
    TNW_CHECK_U64(tnw_fence_update(&fence, &regressed), TNW_ERR_STATE);
    TNW_CHECK_U64(tnw_fence_faults(&fence), TNW_FENCE_FAULT_EPOCH);
    TNW_CHECK(!tnw_fence_authority(&fence));
    TNW_CHECK_U64(tnw_fence_update(&fence, &self), TNW_ERR_STATE);
    TNW_CHECK(!tnw_fence_authority(&fence));

    /* Simultaneous enable is ambiguous and latches. */
    TNW_CHECK_U64(tnw_fence_init(&fence, TNW_OBC_B), TNW_OK);
    tnw_arbiter_sample both = {
        .self_enable = true, .peer_enable = true, .readback_ok = true, .epoch = 4u};
    TNW_CHECK_U64(tnw_fence_update(&fence, &both), TNW_ERR_STATE);
    TNW_CHECK_U64(tnw_fence_faults(&fence), TNW_FENCE_FAULT_AMBIGUOUS);
    TNW_CHECK(!tnw_fence_authority(&fence));

    /* Missing readback latches even with a sole enable. */
    TNW_CHECK_U64(tnw_fence_init(&fence, TNW_OBC_A), TNW_OK);
    tnw_arbiter_sample no_readback = {.self_enable = true, .readback_ok = false, .epoch = 5u};
    TNW_CHECK_U64(tnw_fence_update(&fence, &no_readback), TNW_ERR_STATE);
    TNW_CHECK_U64(tnw_fence_faults(&fence), TNW_FENCE_FAULT_READBACK);
    TNW_CHECK(!tnw_fence_authority(&fence));

    /* Arbiter fault latches. */
    TNW_CHECK_U64(tnw_fence_init(&fence, TNW_OBC_A), TNW_OK);
    tnw_arbiter_sample arb_fault = {
        .self_enable = true, .readback_ok = true, .arbiter_fault = true, .epoch = 6u};
    TNW_CHECK_U64(tnw_fence_update(&fence, &arb_fault), TNW_ERR_STATE);
    TNW_CHECK_U64(tnw_fence_faults(&fence), TNW_FENCE_FAULT_ARBITER);

    /* Checkpoint canonical encode/decode round trip. */
    tnw_checkpoint cp;
    fill_checkpoint(&cp);
    uint8_t encoded[TNW_CHECKPOINT_ENCODED_SIZE];
    TNW_CHECK_U64(tnw_checkpoint_encode(&cp, encoded), TNW_OK);
    tnw_checkpoint decoded;
    TNW_CHECK_U64(tnw_checkpoint_decode(encoded, &decoded), TNW_OK);
    TNW_CHECK_U64(decoded.epoch, cp.epoch);
    TNW_CHECK_U64(decoded.cmd_high_water, cp.cmd_high_water);
    TNW_CHECK_U64(decoded.checkpoint_seq, cp.checkpoint_seq);
    TNW_CHECK_U64(decoded.capture_time, cp.capture_time);
    TNW_CHECK_U64(decoded.health_flags, cp.health_flags);
    TNW_CHECK(decoded.config_digest[0] == cp.config_digest[0]);

    /* Decode rejects corruption, magic, version and reserved fields. */
    for (unsigned i = 0; i < TNW_CHECKPOINT_ENCODED_SIZE; ++i) {
        uint8_t bad[TNW_CHECKPOINT_ENCODED_SIZE];
        for (unsigned j = 0; j < TNW_CHECKPOINT_ENCODED_SIZE; ++j) {
            bad[j] = encoded[j];
        }
        bad[i] = (uint8_t)(bad[i] ^ 0x01u);
        TNW_CHECK_U64(tnw_checkpoint_decode(bad, &decoded), TNW_ERR_CORRUPT);
    }
    uint8_t bad_magic[TNW_CHECKPOINT_ENCODED_SIZE];
    for (unsigned i = 0; i < TNW_CHECKPOINT_ENCODED_SIZE; ++i) {
        bad_magic[i] = encoded[i];
    }
    bad_magic[0] = (uint8_t)'X';
    TNW_CHECK_U64(tnw_checkpoint_decode(bad_magic, &decoded), TNW_ERR_CORRUPT);

    /* Semantic validation: epoch, digest, freshness and health. */
    tnw_peer_policy policy;
    peer_policy(&policy);
    TNW_CHECK_U64(tnw_checkpoint_validate(&cp, &policy), TNW_OK);
    policy.expected_epoch = 8u;
    TNW_CHECK_U64(tnw_checkpoint_validate(&cp, &policy), TNW_ERR_STALE);
    peer_policy(&policy);
    policy.now = cp.capture_time + 101u;
    TNW_CHECK_U64(tnw_checkpoint_validate(&cp, &policy), TNW_ERR_STALE);
    peer_policy(&policy);
    policy.now = cp.capture_time - 1u;
    TNW_CHECK_U64(tnw_checkpoint_validate(&cp, &policy), TNW_ERR_STALE);
    peer_policy(&policy);
    policy.config_digest[3] ^= 0x80u;
    TNW_CHECK_U64(tnw_checkpoint_validate(&cp, &policy), TNW_ERR_DENIED);
    peer_policy(&policy);
    policy.required_health_mask = UINT32_C(0x2);
    TNW_CHECK_U64(tnw_checkpoint_validate(&cp, &policy), TNW_ERR_DENIED);

    /* Peer acceptance rejects replay within an epoch and epoch regression. */
    peer_policy(&policy);
    TNW_CHECK_U64(tnw_fence_init(&fence, TNW_OBC_A), TNW_OK);
    TNW_CHECK(!tnw_fence_peer_valid(&fence));
    TNW_CHECK_U64(tnw_fence_accept_peer(&fence, &cp, &policy), TNW_OK);
    TNW_CHECK(tnw_fence_peer_valid(&fence));
    TNW_CHECK_U64(tnw_fence_accept_peer(&fence, &cp, &policy), TNW_ERR_STALE);
    TNW_CHECK(!tnw_fence_peer_valid(&fence));
    tnw_checkpoint next = cp;
    next.checkpoint_seq = cp.checkpoint_seq + 1u;
    next.cmd_high_water = cp.cmd_high_water + 1u;
    TNW_CHECK_U64(tnw_fence_accept_peer(&fence, &next, &policy), TNW_OK);
    tnw_checkpoint lower_water = next;
    lower_water.checkpoint_seq = next.checkpoint_seq + 1u;
    lower_water.cmd_high_water = next.cmd_high_water - 1u;
    TNW_CHECK_U64(tnw_fence_accept_peer(&fence, &lower_water, &policy), TNW_ERR_STALE);
    tnw_checkpoint lower_epoch = cp;
    lower_epoch.epoch = 6u;
    TNW_CHECK_U64(tnw_fence_accept_peer(&fence, &lower_epoch, &policy), TNW_ERR_STALE);

    /* Argument checks. */
    TNW_CHECK_U64(tnw_fence_init(NULL, TNW_OBC_A), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_checkpoint_encode(NULL, encoded), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_checkpoint_decode(encoded, NULL), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_fence_update(&fence, NULL), TNW_ERR_INVALID);

    return tnw_test_summary("fence_checkpoint");
}
