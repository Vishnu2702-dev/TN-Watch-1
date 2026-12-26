#include "tnw/tnw_sensors.h"

static bool valid_sensor_id(tnw_sensor_id id) {
    return (unsigned)id < TNW_SENSOR_COUNT;
}

tnw_status tnw_sensor_gate_validate(const tnw_sensor_gate *gate) {
    if (!gate) {
        return TNW_ERR_INVALID;
    }
    if (gate->any_count > TNW_SUP_MAX_ANY_GATES) {
        return TNW_ERR_RANGE;
    }
    if ((gate->all_mask & ~((UINT32_C(1) << TNW_SENSOR_COUNT) - 1u)) != 0u) {
        return TNW_ERR_RANGE;
    }
    for (unsigned i = 0; i < (unsigned)gate->any_count; ++i) {
        if (gate->any_mask[i] == 0u ||
            (gate->any_mask[i] & ~((UINT32_C(1) << TNW_SENSOR_COUNT) - 1u)) != 0u) {
            return TNW_ERR_RANGE;
        }
    }
    return TNW_OK;
}

tnw_status tnw_sensors_init(tnw_sensors_ctx *ctx, const tnw_sensor_desc *catalog) {
    if (!ctx || !catalog) {
        return TNW_ERR_INVALID;
    }
    for (unsigned i = 0; i < TNW_SENSOR_COUNT; ++i) {
        const tnw_sensor_desc *d = &catalog[i];
        if (d->axes < 1u || d->axes > TNW_SENSOR_MAX_AXES || d->min_value >= d->max_value ||
            d->max_age == 0u) {
            return TNW_ERR_RANGE;
        }
    }
    *ctx = (tnw_sensors_ctx){0};
    for (unsigned i = 0; i < TNW_SENSOR_COUNT; ++i) {
        ctx->desc[i] = catalog[i];
    }
    ctx->initialized = true;
    return TNW_OK;
}

tnw_status tnw_sensors_update(tnw_sensors_ctx *ctx, tnw_sensor_id id, uint64_t sample_time,
                              const int32_t values[TNW_SENSOR_MAX_AXES], bool valid) {
    if (!ctx || !ctx->initialized || !valid_sensor_id(id)) {
        return TNW_ERR_INVALID;
    }
    unsigned index = (unsigned)id;
    if (!valid) {
        ctx->fault[index] = true;
        return TNW_OK;
    }
    if (!values) {
        return TNW_ERR_INVALID;
    }
    if (ctx->sampled[index] && sample_time <= ctx->sample_time[index]) {
        return TNW_ERR_STALE;
    }
    const tnw_sensor_desc *d = &ctx->desc[index];
    for (unsigned axis = 0; axis < (unsigned)d->axes; ++axis) {
        if (values[axis] < d->min_value || values[axis] > d->max_value) {
            ctx->fault[index] = true;
            return TNW_ERR_RANGE;
        }
    }
    for (unsigned axis = 0; axis < TNW_SENSOR_MAX_AXES; ++axis) {
        ctx->value[index][axis] = axis < (unsigned)d->axes ? values[axis] : 0;
    }
    ctx->sample_time[index] = sample_time;
    ctx->sampled[index] = true;
    ctx->fault[index] = false;
    return TNW_OK;
}

tnw_sensor_state tnw_sensors_status(const tnw_sensors_ctx *ctx, tnw_sensor_id id,
                                    tnw_time_t now) {
    if (!ctx || !ctx->initialized || !valid_sensor_id(id)) {
        return TNW_SENSOR_UNKNOWN;
    }
    unsigned index = (unsigned)id;
    if (ctx->fault[index]) {
        return TNW_SENSOR_FAULT;
    }
    if (!ctx->sampled[index]) {
        return TNW_SENSOR_UNKNOWN;
    }
    if (now < ctx->sample_time[index] ||
        now - ctx->sample_time[index] > ctx->desc[index].max_age) {
        return TNW_SENSOR_STALE;
    }
    return TNW_SENSOR_OK;
}

uint32_t tnw_sensors_healthy_mask(const tnw_sensors_ctx *ctx, tnw_time_t now) {
    uint32_t mask = 0u;
    for (unsigned i = 0; i < TNW_SENSOR_COUNT; ++i) {
        if (tnw_sensors_status(ctx, (tnw_sensor_id)i, now) == TNW_SENSOR_OK) {
            mask |= UINT32_C(1) << i;
        }
    }
    return mask;
}

tnw_status tnw_sensors_check(const tnw_sensors_ctx *ctx, tnw_time_t now,
                             const tnw_sensor_gate *gate) {
    if (!ctx || !ctx->initialized) {
        return TNW_ERR_INVALID;
    }
    tnw_status validation = tnw_sensor_gate_validate(gate);
    if (validation != TNW_OK) {
        return validation;
    }
    uint32_t healthy = tnw_sensors_healthy_mask(ctx, now);
    if ((healthy & gate->all_mask) != gate->all_mask) {
        return TNW_ERR_DENIED;
    }
    for (unsigned i = 0; i < (unsigned)gate->any_count; ++i) {
        if ((healthy & gate->any_mask[i]) == 0u) {
            return TNW_ERR_DENIED;
        }
    }
    return TNW_OK;
}
