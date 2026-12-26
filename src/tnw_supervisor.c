#include "tnw/tnw_supervisor.h"

tnw_status tnw_supervisor_policy_validate(const tnw_supervisor_policy *policy) {
    if (!policy) {
        return TNW_ERR_INVALID;
    }
    return tnw_sensor_gate_validate(&policy->nominal_sensors);
}

tnw_status tnw_supervisor_init(tnw_supervisor_ctx *ctx, const tnw_supervisor_policy *policy) {
    if (!ctx || !policy) {
        return TNW_ERR_INVALID;
    }
    tnw_status status = tnw_supervisor_policy_validate(policy);
    if (status != TNW_OK) {
        return status;
    }
    *ctx = (tnw_supervisor_ctx){.initialized = true, .policy = *policy, .mode = TNW_MODE_BOOT};
    return TNW_OK;
}

tnw_status tnw_supervisor_report_selftest(tnw_supervisor_ctx *ctx, bool passed) {
    if (!ctx || !ctx->initialized) {
        return TNW_ERR_INVALID;
    }
    ctx->selftest_passed = passed;
    if (!passed) {
        ctx->mode = TNW_MODE_EMERGENCY;
        ctx->emergency_latched = true;
    }
    return TNW_OK;
}

static bool valid_health(const tnw_supervisor_health *health) {
    return health && (unsigned)health->eps.state <= (unsigned)TNW_EPS_EMERGENCY;
}

static bool health_critical(const tnw_supervisor_health *health) {
    return health->fence_faults != 0u || health->eps.state == TNW_EPS_EMERGENCY;
}

static bool sensors_ok(const tnw_supervisor_ctx *ctx, const tnw_supervisor_health *health) {
    return health->sensors &&
           tnw_sensors_check(health->sensors, health->now, &ctx->policy.nominal_sensors) == TNW_OK;
}

static bool peer_ok(const tnw_supervisor_ctx *ctx, const tnw_supervisor_health *health) {
    return !ctx->policy.require_peer_checkpoint_nominal || health->peer_checkpoint_valid;
}

static void enter_emergency(tnw_supervisor_ctx *ctx) {
    ctx->mode = TNW_MODE_EMERGENCY;
    ctx->emergency_latched = true;
}

tnw_status tnw_supervisor_tick(tnw_supervisor_ctx *ctx, const tnw_supervisor_health *health,
                               tnw_supervisor_outputs *out) {
    if (!ctx || !ctx->initialized || !out || !valid_health(health)) {
        return TNW_ERR_INVALID;
    }

    bool gate_ok = sensors_ok(ctx, health);
    bool peer_gate = peer_ok(ctx, health);
    bool critical = health_critical(health);
    bool authority = health->fence_authority && health->fence_faults == 0u;

    switch (ctx->mode) {
    case TNW_MODE_BOOT:
        if (critical) {
            enter_emergency(ctx);
        } else if (ctx->selftest_passed && authority) {
            ctx->mode = TNW_MODE_SAFE;
        }
        break;
    case TNW_MODE_EMERGENCY:
        /* Latched until an authorised RECOVERY command. */
        break;
    case TNW_MODE_RECOVERY:
        if (!critical && ctx->selftest_passed && authority && peer_gate) {
            ctx->mode = TNW_MODE_SAFE;
            ctx->emergency_latched = false;
        }
        break;
    case TNW_MODE_SAFE:
        if (critical) {
            enter_emergency(ctx);
        }
        break;
    case TNW_MODE_LOW_POWER:
        if (critical) {
            enter_emergency(ctx);
        } else if (!authority || health->eps.state == TNW_EPS_SAFE) {
            ctx->mode = TNW_MODE_SAFE;
        }
        break;
    case TNW_MODE_NOMINAL:
        if (critical) {
            enter_emergency(ctx);
        } else if (!authority) {
            ctx->mode = TNW_MODE_SAFE;
        } else if (health->eps.state == TNW_EPS_LOW_POWER) {
            ctx->mode = TNW_MODE_LOW_POWER;
        } else if (health->eps.state != TNW_EPS_NOMINAL || health->eps.active_faults != 0u ||
                   !gate_ok || !peer_gate || !ctx->selftest_passed) {
            ctx->mode = TNW_MODE_SAFE;
        }
        break;
    default:
        return TNW_ERR_STATE;
    }

    uint32_t faults = 0u;
    if (!ctx->selftest_passed) {
        faults |= TNW_SUP_FAULT_SELFTEST;
    }
    if (!authority) {
        faults |= TNW_SUP_FAULT_FENCE;
    }
    if (health->eps.active_faults != 0u || health->eps.state == TNW_EPS_EMERGENCY) {
        faults |= TNW_SUP_FAULT_EPS;
    }
    if (!gate_ok) {
        faults |= TNW_SUP_FAULT_SENSOR;
    }
    if (!peer_gate) {
        faults |= TNW_SUP_FAULT_PEER;
    }
    if (ctx->emergency_latched) {
        faults |= TNW_SUP_FAULT_EMERGENCY_LATCHED;
    }

    uint32_t selected = 0u;
    if (authority) {
        switch (ctx->mode) {
        case TNW_MODE_NOMINAL:
            selected = health->eps.nominal_mask;
            break;
        case TNW_MODE_LOW_POWER:
            selected = health->eps.low_power_mask;
            break;
        case TNW_MODE_EMERGENCY:
            selected = health->eps.emergency_mask;
            break;
        case TNW_MODE_BOOT:
        case TNW_MODE_SAFE:
        case TNW_MODE_RECOVERY:
        default:
            selected = health->eps.safe_mask;
            break;
        }
    }

    bool payload_permit = ctx->mode == TNW_MODE_NOMINAL && authority && gate_ok && peer_gate &&
                          ctx->selftest_passed && health->eps.state == TNW_EPS_NOMINAL &&
                          health->eps.active_faults == 0u &&
                          (selected & TNW_LOAD_PAYLOAD) != 0u &&
                          (health->eps.nominal_mask & TNW_LOAD_PAYLOAD) != 0u &&
                          (health->eps.latched_lcl_mask & TNW_LOAD_PAYLOAD) == 0u;

    *out = (tnw_supervisor_outputs){.mode = ctx->mode,
                                    .load_mask = selected,
                                    .fault_flags = faults,
                                    .payload_permit = payload_permit,
                                    .hazardous_inhibit = ctx->mode != TNW_MODE_NOMINAL,
                                    .sensor_gate_ok = gate_ok,
                                    .emergency_latched = ctx->emergency_latched};
    return TNW_OK;
}

static bool nominal_ready(const tnw_supervisor_ctx *ctx, const tnw_supervisor_health *health) {
    return ctx->selftest_passed && health->fence_authority && health->fence_faults == 0u &&
           health->eps.state == TNW_EPS_NOMINAL && health->eps.active_faults == 0u &&
           sensors_ok(ctx, health) && peer_ok(ctx, health);
}

tnw_status tnw_supervisor_command(tnw_supervisor_ctx *ctx, const tnw_supervisor_health *health,
                                  tnw_mode target, bool authorized) {
    if (!ctx || !ctx->initialized || !valid_health(health)) {
        return TNW_ERR_INVALID;
    }
    if (!authorized) {
        return TNW_ERR_DENIED;
    }
    if (target == TNW_MODE_SAFE) {
        if (ctx->mode == TNW_MODE_SAFE || ctx->mode == TNW_MODE_NOMINAL ||
            ctx->mode == TNW_MODE_LOW_POWER) {
            ctx->mode = TNW_MODE_SAFE;
            return TNW_OK;
        }
        return TNW_ERR_STATE;
    }
    if (target == TNW_MODE_NOMINAL) {
        if (ctx->mode != TNW_MODE_SAFE && ctx->mode != TNW_MODE_LOW_POWER) {
            return TNW_ERR_STATE;
        }
        if (!nominal_ready(ctx, health)) {
            return TNW_ERR_DENIED;
        }
        ctx->mode = TNW_MODE_NOMINAL;
        return TNW_OK;
    }
    if (target == TNW_MODE_RECOVERY) {
        if (ctx->mode != TNW_MODE_EMERGENCY) {
            return TNW_ERR_STATE;
        }
        ctx->mode = TNW_MODE_RECOVERY;
        ctx->selftest_passed = false;
        return TNW_OK;
    }
    return TNW_ERR_INVALID;
}
