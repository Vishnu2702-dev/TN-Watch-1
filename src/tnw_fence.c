#include "tnw/tnw_fence.h"
#include "tnw/tnw_crc32.h"

static void put_u16le(uint8_t *out, uint16_t value) {
    out[0] = (uint8_t)(value & 0xFFu);
    out[1] = (uint8_t)((value >> 8u) & 0xFFu);
}

static void put_u32le(uint8_t *out, uint32_t value) {
    for (unsigned i = 0; i < 4u; ++i) {
        out[i] = (uint8_t)((value >> (8u * i)) & 0xFFu);
    }
}

static void put_u64le(uint8_t *out, uint64_t value) {
    for (unsigned i = 0; i < 8u; ++i) {
        out[i] = (uint8_t)((value >> (8u * i)) & 0xFFu);
    }
}

static uint16_t get_u16le(const uint8_t *in) {
    return (uint16_t)((uint16_t)in[0] | (uint16_t)((uint16_t)in[1] << 8u));
}

static uint32_t get_u32le(const uint8_t *in) {
    uint32_t value = 0;
    for (unsigned i = 0; i < 4u; ++i) {
        value |= (uint32_t)in[i] << (8u * i);
    }
    return value;
}

static uint64_t get_u64le(const uint8_t *in) {
    uint64_t value = 0;
    for (unsigned i = 0; i < 8u; ++i) {
        value |= (uint64_t)in[i] << (8u * i);
    }
    return value;
}

tnw_status tnw_fence_init(tnw_fence_ctx *ctx, tnw_obc_id self) {
    if (!ctx) {
        return TNW_ERR_INVALID;
    }
    if (self != TNW_OBC_A && self != TNW_OBC_B) {
        return TNW_ERR_INVALID;
    }
    *ctx = (tnw_fence_ctx){.self = self, .configured = true};
    return TNW_OK;
}

tnw_status tnw_fence_update(tnw_fence_ctx *ctx, const tnw_arbiter_sample *sample) {
    if (!ctx || !ctx->configured || !sample) {
        return TNW_ERR_INVALID;
    }
    /* Latching is permanent until controlled re-initialisation. */
    if (ctx->fault_latched != 0u) {
        ctx->grant_held = false;
        return TNW_ERR_STATE;
    }
    if (ctx->have_sample && sample->epoch < ctx->max_epoch) {
        ctx->fault_latched |= TNW_FENCE_FAULT_EPOCH;
    }
    if (sample->arbiter_fault) {
        ctx->fault_latched |= TNW_FENCE_FAULT_ARBITER;
    }
    if (!sample->readback_ok) {
        ctx->fault_latched |= TNW_FENCE_FAULT_READBACK;
    }
    if (sample->self_enable && sample->peer_enable) {
        ctx->fault_latched |= TNW_FENCE_FAULT_AMBIGUOUS;
    }
    if (!ctx->have_sample || sample->epoch > ctx->max_epoch) {
        ctx->max_epoch = sample->epoch;
    }
    ctx->sample = *sample;
    ctx->have_sample = true;
    ctx->grant_held = (ctx->fault_latched == 0u) && sample->self_enable &&
                      !sample->peer_enable && sample->readback_ok && !sample->arbiter_fault;
    return ctx->fault_latched == 0u ? TNW_OK : TNW_ERR_STATE;
}

bool tnw_fence_authority(const tnw_fence_ctx *ctx) {
    return ctx && ctx->configured && ctx->have_sample && ctx->grant_held &&
           ctx->fault_latched == 0u;
}

uint32_t tnw_fence_faults(const tnw_fence_ctx *ctx) {
    return ctx ? ctx->fault_latched : UINT32_MAX;
}

uint32_t tnw_fence_epoch(const tnw_fence_ctx *ctx) {
    return (ctx && ctx->have_sample) ? ctx->sample.epoch : 0u;
}

tnw_status tnw_checkpoint_encode(const tnw_checkpoint *checkpoint,
                                 uint8_t out[TNW_CHECKPOINT_ENCODED_SIZE]) {
    if (!checkpoint || !out) {
        return TNW_ERR_INVALID;
    }
    out[0] = (uint8_t)'T';
    out[1] = (uint8_t)'N';
    out[2] = (uint8_t)'C';
    out[3] = (uint8_t)'1';
    put_u16le(&out[4], (uint16_t)TNW_CHECKPOINT_VERSION);
    put_u16le(&out[6], 0u);
    put_u32le(&out[8], checkpoint->epoch);
    put_u32le(&out[12], checkpoint->mode);
    put_u64le(&out[16], checkpoint->cmd_high_water);
    put_u64le(&out[24], checkpoint->checkpoint_seq);
    put_u64le(&out[32], checkpoint->capture_time);
    for (unsigned i = 0; i < TNW_FW_DIGEST_BYTES; ++i) {
        out[40u + i] = checkpoint->config_digest[i];
    }
    put_u32le(&out[56], checkpoint->health_flags);
    uint32_t crc = tnw_crc32(out, 60u);
    put_u32le(&out[60], crc);
    return TNW_OK;
}

tnw_status tnw_checkpoint_decode(const uint8_t in[TNW_CHECKPOINT_ENCODED_SIZE],
                                 tnw_checkpoint *out) {
    if (!in || !out) {
        return TNW_ERR_INVALID;
    }
    if (in[0] != (uint8_t)'T' || in[1] != (uint8_t)'N' || in[2] != (uint8_t)'C' ||
        in[3] != (uint8_t)'1') {
        return TNW_ERR_CORRUPT;
    }
    if (get_u16le(&in[4]) != (uint16_t)TNW_CHECKPOINT_VERSION || get_u16le(&in[6]) != 0u) {
        return TNW_ERR_CORRUPT;
    }
    if (get_u32le(&in[60]) != tnw_crc32(in, 60u)) {
        return TNW_ERR_CORRUPT;
    }
    tnw_checkpoint decoded = {0};
    decoded.epoch = get_u32le(&in[8]);
    decoded.mode = get_u32le(&in[12]);
    decoded.cmd_high_water = get_u64le(&in[16]);
    decoded.checkpoint_seq = get_u64le(&in[24]);
    decoded.capture_time = get_u64le(&in[32]);
    for (unsigned i = 0; i < TNW_FW_DIGEST_BYTES; ++i) {
        decoded.config_digest[i] = in[40u + i];
    }
    decoded.health_flags = get_u32le(&in[56]);
    *out = decoded;
    return TNW_OK;
}

tnw_status tnw_checkpoint_validate(const tnw_checkpoint *checkpoint,
                                   const tnw_peer_policy *policy) {
    if (!checkpoint || !policy) {
        return TNW_ERR_INVALID;
    }
    if (checkpoint->epoch != policy->expected_epoch) {
        return TNW_ERR_STALE;
    }
    if (checkpoint->capture_time > policy->now) {
        return TNW_ERR_STALE;
    }
    if (policy->max_age == 0u || policy->now - checkpoint->capture_time > policy->max_age) {
        return TNW_ERR_STALE;
    }
    for (unsigned i = 0; i < TNW_FW_DIGEST_BYTES; ++i) {
        if (checkpoint->config_digest[i] != policy->config_digest[i]) {
            return TNW_ERR_DENIED;
        }
    }
    if ((checkpoint->health_flags & policy->required_health_mask) !=
        policy->required_health_mask) {
        return TNW_ERR_DENIED;
    }
    return TNW_OK;
}

tnw_status tnw_fence_accept_peer(tnw_fence_ctx *ctx, const tnw_checkpoint *checkpoint,
                                 const tnw_peer_policy *policy) {
    if (!ctx || !ctx->configured || !checkpoint || !policy) {
        return TNW_ERR_INVALID;
    }
    tnw_status status = tnw_checkpoint_validate(checkpoint, policy);
    if (status == TNW_OK && ctx->have_peer_baseline) {
        if (checkpoint->epoch < ctx->peer_epoch) {
            status = TNW_ERR_STALE;
        } else if (checkpoint->epoch == ctx->peer_epoch &&
                   checkpoint->checkpoint_seq <= ctx->peer_checkpoint_seq) {
            status = TNW_ERR_STALE;
        } else if (checkpoint->epoch == ctx->peer_epoch &&
                   checkpoint->cmd_high_water < ctx->peer_cmd_high_water) {
            status = TNW_ERR_STALE;
        }
    }
    if (status != TNW_OK) {
        ctx->peer_valid = false;
        return status;
    }
    ctx->have_peer_baseline = true;
    ctx->peer_valid = true;
    ctx->peer_epoch = checkpoint->epoch;
    ctx->peer_checkpoint_seq = checkpoint->checkpoint_seq;
    ctx->peer_cmd_high_water = checkpoint->cmd_high_water;
    ctx->peer_health_flags = checkpoint->health_flags;
    return TNW_OK;
}

bool tnw_fence_peer_valid(const tnw_fence_ctx *ctx) {
    return ctx && ctx->peer_valid;
}
