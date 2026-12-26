#include "tnw/tnw_payload.h"

static bool valid_instrument(tnw_instrument instrument) {
    return (unsigned)instrument < (unsigned)TNW_INSTRUMENT_COUNT;
}

tnw_status tnw_payload_validate_policy(const tnw_payload_policy *policy) {
    if (!policy) {
        return TNW_ERR_INVALID;
    }
    if (policy->max_credits == 0u || policy->max_credits > TNW_PAYLOAD_MAX_DESCRIPTORS ||
        policy->max_outstanding == 0u || policy->max_outstanding > policy->max_credits ||
        policy->acquisition_timeout == 0u) {
        return TNW_ERR_RANGE;
    }
    for (unsigned i = 0; i < (unsigned)TNW_INSTRUMENT_COUNT; ++i) {
        if (policy->max_product_bytes[i] == 0u) {
            return TNW_ERR_RANGE;
        }
    }
    return TNW_OK;
}

tnw_status tnw_payload_init(tnw_payload_ctx *ctx, const tnw_payload_policy *policy) {
    if (!ctx || !policy) {
        return TNW_ERR_INVALID;
    }
    tnw_status status = tnw_payload_validate_policy(policy);
    if (status != TNW_OK) {
        return status;
    }
    *ctx = (tnw_payload_ctx){.initialized = true, .policy = *policy};
    return TNW_OK;
}

static tnw_payload_descriptor *find_mut(tnw_payload_ctx *ctx, uint64_t descriptor_id) {
    if (!ctx || !ctx->initialized || descriptor_id == 0u) {
        return NULL;
    }
    for (unsigned i = 0; i < TNW_PAYLOAD_MAX_DESCRIPTORS; ++i) {
        if (ctx->slots[i].state != TNW_DESC_FREE &&
            ctx->slots[i].descriptor_id == descriptor_id) {
            return &ctx->slots[i];
        }
    }
    return NULL;
}

const tnw_payload_descriptor *tnw_payload_find(const tnw_payload_ctx *ctx,
                                                uint64_t descriptor_id) {
    if (!ctx || !ctx->initialized || descriptor_id == 0u) {
        return NULL;
    }
    for (unsigned i = 0; i < TNW_PAYLOAD_MAX_DESCRIPTORS; ++i) {
        if (ctx->slots[i].state != TNW_DESC_FREE &&
            ctx->slots[i].descriptor_id == descriptor_id) {
            return &ctx->slots[i];
        }
    }
    return NULL;
}

const tnw_payload_descriptor *tnw_payload_find_request(const tnw_payload_ctx *ctx,
                                                       uint64_t request_id) {
    if (!ctx || !ctx->initialized || request_id == 0u) {
        return NULL;
    }
    for (unsigned i = 0; i < TNW_PAYLOAD_MAX_DESCRIPTORS; ++i) {
        if (ctx->slots[i].state != TNW_DESC_FREE && ctx->slots[i].request_id == request_id) {
            return &ctx->slots[i];
        }
    }
    return NULL;
}

tnw_status tnw_payload_submit(tnw_payload_ctx *ctx, uint64_t now, bool permitted,
                              uint64_t request_id, tnw_instrument instrument, uint32_t mode,
                              uint64_t *out_descriptor_id) {
    if (!ctx || !ctx->initialized || !out_descriptor_id || request_id == 0u ||
        !valid_instrument(instrument)) {
        return TNW_ERR_INVALID;
    }
    if (!permitted) {
        return TNW_ERR_DENIED;
    }
    const tnw_payload_descriptor *existing = tnw_payload_find_request(ctx, request_id);
    if (existing) {
        *out_descriptor_id = existing->descriptor_id;
        return TNW_ERR_BUSY;
    }
    if (ctx->used_credits >= ctx->policy.max_credits ||
        ctx->outstanding >= ctx->policy.max_outstanding ||
        ctx->next_descriptor_id == UINT64_MAX) {
        return TNW_ERR_FULL;
    }
    for (unsigned i = 0; i < TNW_PAYLOAD_MAX_DESCRIPTORS; ++i) {
        if (ctx->slots[i].state != TNW_DESC_FREE) {
            continue;
        }
        uint64_t id = ++ctx->next_descriptor_id;
        ctx->slots[i] = (tnw_payload_descriptor){.state = TNW_DESC_ACQUIRING,
                                                 .instrument = (uint32_t)instrument,
                                                 .mode = mode,
                                                 .request_id = request_id,
                                                 .descriptor_id = id,
                                                 .submitted_time = now};
        ctx->used_credits++;
        ctx->outstanding++;
        *out_descriptor_id = id;
        return TNW_OK;
    }
    return TNW_ERR_FULL;
}

static tnw_status quarantine(tnw_payload_ctx *ctx, tnw_payload_descriptor *slot,
                             tnw_status reason) {
    slot->state = TNW_DESC_QUARANTINED;
    slot->crc_ok = false;
    ctx->outstanding--;
    ctx->quarantined_count++;
    return reason;
}

tnw_status tnw_payload_complete(tnw_payload_ctx *ctx, uint64_t descriptor_id, uint64_t sequence,
                                uint64_t byte_count, bool crc_ok, uint64_t capture_time,
                                uint64_t now) {
    if (!ctx || !ctx->initialized) {
        return TNW_ERR_INVALID;
    }
    tnw_payload_descriptor *slot = find_mut(ctx, descriptor_id);
    if (!slot) {
        return TNW_ERR_STALE;
    }
    if (slot->state != TNW_DESC_ACQUIRING) {
        return TNW_ERR_STATE;
    }
    unsigned instrument = slot->instrument;
    if (sequence == 0u) {
        return quarantine(ctx, slot, TNW_ERR_CORRUPT);
    }
    if (ctx->have_sequence[instrument] && sequence <= ctx->last_sequence[instrument]) {
        return quarantine(ctx, slot, TNW_ERR_STALE);
    }
    if (byte_count == 0u || byte_count > ctx->policy.max_product_bytes[instrument]) {
        return quarantine(ctx, slot, TNW_ERR_RANGE);
    }
    if (!crc_ok) {
        return quarantine(ctx, slot, TNW_ERR_CORRUPT);
    }
    if (capture_time > now || capture_time < slot->submitted_time) {
        return quarantine(ctx, slot, TNW_ERR_RANGE);
    }

    slot->state = TNW_DESC_READY;
    slot->sequence = sequence;
    slot->byte_count = byte_count;
    slot->capture_time = capture_time;
    slot->completed_time = now;
    slot->crc_ok = true;
    ctx->last_sequence[instrument] = sequence;
    ctx->have_sequence[instrument] = true;
    ctx->outstanding--;
    ctx->completed_count++;
    return TNW_OK;
}

tnw_status tnw_payload_downlink_done(tnw_payload_ctx *ctx, uint64_t descriptor_id) {
    if (!ctx || !ctx->initialized) {
        return TNW_ERR_INVALID;
    }
    tnw_payload_descriptor *slot = find_mut(ctx, descriptor_id);
    if (!slot) {
        return TNW_ERR_STALE;
    }
    if (slot->state != TNW_DESC_READY) {
        return TNW_ERR_STATE;
    }
    *slot = (tnw_payload_descriptor){.state = TNW_DESC_FREE};
    ctx->used_credits--;
    ctx->downlinked_count++;
    return TNW_OK;
}

tnw_status tnw_payload_expire(tnw_payload_ctx *ctx, uint64_t now) {
    if (!ctx || !ctx->initialized) {
        return TNW_ERR_INVALID;
    }
    for (unsigned i = 0; i < TNW_PAYLOAD_MAX_DESCRIPTORS; ++i) {
        tnw_payload_descriptor *slot = &ctx->slots[i];
        if (slot->state != TNW_DESC_ACQUIRING) {
            continue;
        }
        if (now >= slot->submitted_time &&
            now - slot->submitted_time >= ctx->policy.acquisition_timeout) {
            slot->state = TNW_DESC_QUARANTINED;
            ctx->outstanding--;
            ctx->quarantined_count++;
            ctx->timeout_count++;
        }
    }
    return TNW_OK;
}

tnw_status tnw_payload_purge(tnw_payload_ctx *ctx, uint64_t descriptor_id) {
    if (!ctx || !ctx->initialized) {
        return TNW_ERR_INVALID;
    }
    tnw_payload_descriptor *slot = find_mut(ctx, descriptor_id);
    if (!slot) {
        return TNW_ERR_STALE;
    }
    if (slot->state != TNW_DESC_QUARANTINED) {
        return TNW_ERR_STATE;
    }
    *slot = (tnw_payload_descriptor){.state = TNW_DESC_FREE};
    ctx->used_credits--;
    return TNW_OK;
}

uint32_t tnw_payload_credits_used(const tnw_payload_ctx *ctx) {
    return ctx ? ctx->used_credits : 0u;
}

uint32_t tnw_payload_quarantine_count(const tnw_payload_ctx *ctx) {
    return ctx ? ctx->quarantined_count : 0u;
}
