#include "tnw/tnw_eps.h"

static bool subset(uint32_t inner, uint32_t outer) {
    return (inner & ~outer) == 0u;
}

tnw_status tnw_eps_validate_policy(const tnw_eps_policy *policy) {
    if (!policy) {
        return TNW_ERR_INVALID;
    }
    if (policy->max_age == 0u) {
        return TNW_ERR_RANGE;
    }
    if (policy->battery_critical_mv < 0 ||
        policy->battery_critical_mv > policy->battery_low_mv ||
        policy->battery_low_mv >= policy->battery_max_mv) {
        return TNW_ERR_RANGE;
    }
    if (policy->battery_min_temp_mc > policy->battery_low_temp_mc ||
        policy->battery_low_temp_mc >= policy->battery_high_temp_mc ||
        policy->battery_high_temp_mc >= policy->battery_crit_temp_mc) {
        return TNW_ERR_RANGE;
    }
    if (policy->battery_crit_soc_per_mille > policy->battery_low_soc_per_mille ||
        policy->battery_low_soc_per_mille > 1000u) {
        return TNW_ERR_RANGE;
    }
    if (policy->max_charge_ma <= 0 || policy->max_discharge_ma <= 0) {
        return TNW_ERR_RANGE;
    }
    if ((policy->nominal_mask & ~TNW_LOAD_ALL) != 0u ||
        (policy->low_power_mask & ~TNW_LOAD_ALL) != 0u ||
        (policy->safe_mask & ~TNW_LOAD_ALL) != 0u ||
        (policy->emergency_mask & ~TNW_LOAD_ALL) != 0u) {
        return TNW_ERR_RANGE;
    }
    if (!subset(policy->low_power_mask, policy->nominal_mask) ||
        !subset(policy->safe_mask, policy->nominal_mask) ||
        !subset(policy->emergency_mask, policy->low_power_mask)) {
        return TNW_ERR_RANGE;
    }
    return TNW_OK;
}

tnw_status tnw_eps_init(tnw_eps_ctx *ctx, const tnw_eps_policy *policy) {
    if (!ctx || !policy) {
        return TNW_ERR_INVALID;
    }
    tnw_status status = tnw_eps_validate_policy(policy);
    if (status != TNW_OK) {
        return status;
    }
    *ctx = (tnw_eps_ctx){.initialized = true, .policy = *policy, .latched_lcl_mask = 0u};
    return TNW_OK;
}

static void zero_masks(tnw_eps_outputs *out) {
    out->safe_mask = 0u;
    out->low_power_mask = 0u;
    out->nominal_mask = 0u;
    out->emergency_mask = 0u;
}

static void set_candidate_masks(const tnw_eps_ctx *ctx, tnw_eps_outputs *out) {
    uint32_t allowed = TNW_LOAD_ALL & ~ctx->latched_lcl_mask;
    out->safe_mask = ctx->policy.safe_mask & allowed;
    out->low_power_mask = ctx->policy.low_power_mask & allowed;
    out->nominal_mask = ctx->policy.nominal_mask & allowed;
    out->emergency_mask = ctx->policy.emergency_mask & allowed;
}

static tnw_status evaluate_internal(tnw_eps_ctx *ctx, const tnw_eps_sample *sample, tnw_time_t now,
                                    tnw_eps_outputs *out) {
    const tnw_eps_policy *p = &ctx->policy;
    *out = (tnw_eps_outputs){0};
    out->latched_lcl_mask = ctx->latched_lcl_mask;

    if (!sample->valid) {
        out->state = TNW_EPS_SAFE;
        out->active_faults = TNW_EPS_FAULT_INVALID | TNW_EPS_FAULT_LCL;
        return TNW_OK;
    }
    if (sample->sample_time > now || now - sample->sample_time > p->max_age) {
        out->state = TNW_EPS_SAFE;
        out->active_faults = TNW_EPS_FAULT_STALE | TNW_EPS_FAULT_LCL;
        return TNW_OK;
    }

    /* The telemetry frame is fresh; latch LCL trips even if another value is
     * later found out of range. */
    ctx->latched_lcl_mask |= sample->lcl_trip_mask & TNW_LOAD_ALL;
    out->latched_lcl_mask = ctx->latched_lcl_mask;

    bool range_bad = false;
    bool low = false;
    bool critical = false;
    uint32_t faults = 0u;

    if (sample->battery_mv < 0) {
        range_bad = true;
    } else if (sample->battery_mv > p->battery_max_mv) {
        critical = true;
        faults |= TNW_EPS_FAULT_OVERVOLTAGE;
    } else if (sample->battery_mv < p->battery_critical_mv) {
        critical = true;
        faults |= TNW_EPS_FAULT_BATTERY_CRITICAL;
    } else if (sample->battery_mv < p->battery_low_mv) {
        low = true;
        faults |= TNW_EPS_FAULT_BATTERY_LOW;
    }

    if (sample->battery_soc_per_mille > 1000u) {
        range_bad = true;
    } else if (sample->battery_soc_per_mille <= p->battery_crit_soc_per_mille) {
        critical = true;
        faults |= TNW_EPS_FAULT_SOC_CRITICAL;
    } else if (sample->battery_soc_per_mille <= p->battery_low_soc_per_mille) {
        low = true;
        faults |= TNW_EPS_FAULT_SOC_LOW;
    }

    if (sample->battery_temp_mc < p->battery_min_temp_mc) {
        range_bad = true;
    } else if (sample->battery_temp_mc >= p->battery_crit_temp_mc) {
        critical = true;
        faults |= TNW_EPS_FAULT_TEMP_CRITICAL;
    } else if (sample->battery_temp_mc >= p->battery_high_temp_mc) {
        low = true;
        faults |= TNW_EPS_FAULT_TEMP_HIGH;
    } else if (sample->battery_temp_mc <= p->battery_low_temp_mc) {
        low = true;
        faults |= TNW_EPS_FAULT_TEMP_LOW;
    }

    int64_t current = (int64_t)sample->battery_current_ma;
    if (current > (int64_t)p->max_charge_ma) {
        critical = true;
        faults |= TNW_EPS_FAULT_OVERCURRENT_CHARGE;
    } else if (current < -(int64_t)p->max_discharge_ma) {
        critical = true;
        faults |= TNW_EPS_FAULT_OVERCURRENT_DISCHARGE;
    }

    if (sample->eps_fault) {
        critical = true;
        faults |= TNW_EPS_FAULT_EPS;
    }

    if (range_bad) {
        out->state = TNW_EPS_SAFE;
        out->active_faults = faults | TNW_EPS_FAULT_RANGE | TNW_EPS_FAULT_LCL;
        zero_masks(out);
        return TNW_OK;
    }

    uint64_t solar_mw = 0u;
    for (unsigned i = 0; i < 2u; ++i) {
        uint32_t bit = UINT32_C(1) << i;
        if ((sample->mppt_valid_mask & bit) == 0u) {
            faults |= TNW_EPS_FAULT_MPPT;
            continue;
        }
        if (sample->mppt_mv[i] < 0 || sample->mppt_ma[i] < 0) {
            faults |= TNW_EPS_FAULT_MPPT;
            continue;
        }
        uint64_t mv = (uint64_t)sample->mppt_mv[i];
        uint64_t ma = (uint64_t)sample->mppt_ma[i];
        uint64_t mw = (mv * ma) / 1000u;
        if (UINT64_MAX - solar_mw < mw) {
            solar_mw = UINT64_MAX;
        } else {
            solar_mw += mw;
        }
    }
    if (solar_mw > UINT32_MAX) {
        solar_mw = UINT32_MAX;
    }

    out->solar_power_mw = solar_mw;
    if (ctx->latched_lcl_mask != 0u) {
        faults |= TNW_EPS_FAULT_LCL;
    }
    out->active_faults = faults;
    set_candidate_masks(ctx, out);

    if (critical) {
        out->state = TNW_EPS_EMERGENCY;
    } else if (low) {
        out->state = TNW_EPS_LOW_POWER;
    } else {
        out->state = TNW_EPS_NOMINAL;
    }
    return TNW_OK;
}

tnw_status tnw_eps_evaluate(tnw_eps_ctx *ctx, const tnw_eps_sample *sample, tnw_time_t now,
                            tnw_eps_outputs *out) {
    if (!ctx || !ctx->initialized || !sample || !out) {
        return TNW_ERR_INVALID;
    }
    return evaluate_internal(ctx, sample, now, out);
}

tnw_status tnw_eps_reset_lcl(tnw_eps_ctx *ctx, uint32_t mask, const tnw_eps_sample *sample,
                             tnw_time_t now, tnw_eps_outputs *out) {
    if (!ctx || !ctx->initialized || !sample || !out) {
        return TNW_ERR_INVALID;
    }
    if (mask == 0u || (mask & ~TNW_LOAD_ALL) != 0u) {
        return TNW_ERR_INVALID;
    }
    if ((mask & ~ctx->latched_lcl_mask) != 0u) {
        return TNW_ERR_STATE;
    }
    if (!sample->valid || sample->sample_time > now || now - sample->sample_time > ctx->policy.max_age) {
        return TNW_ERR_STALE;
    }
    if ((sample->lcl_trip_mask & mask) != 0u) {
        return TNW_ERR_BUSY;
    }
    ctx->latched_lcl_mask &= ~mask;
    return evaluate_internal(ctx, sample, now, out);
}
