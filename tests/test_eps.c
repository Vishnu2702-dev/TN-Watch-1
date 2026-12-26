#include "tnw/tnw_eps.h"
#include "test_util.h"
#include <limits.h>

static void sim_policy(tnw_eps_policy *p) {
    *p = (tnw_eps_policy){
        .max_age = 50u,
        .battery_critical_mv = 9000,
        .battery_low_mv = 10000,
        .battery_max_mv = 16800,
        .battery_min_temp_mc = -20000,
        .battery_low_temp_mc = 0,
        .battery_high_temp_mc = 45000,
        .battery_crit_temp_mc = 55000,
        .battery_crit_soc_per_mille = 100u,
        .battery_low_soc_per_mille = 250u,
        .max_charge_ma = 2000,
        .max_discharge_ma = 3000,
        .nominal_mask = TNW_LOAD_ALL,
        .low_power_mask = TNW_LOAD_HK | TNW_LOAD_COMMS | TNW_LOAD_ADCS | TNW_LOAD_THERMAL,
        .safe_mask = TNW_LOAD_HK,
        .emergency_mask = TNW_LOAD_HK,
    };
}

static tnw_eps_sample sim_sample(uint64_t t) {
    tnw_eps_sample s = {.valid = true,
                        .sample_time = t,
                        .battery_mv = 12000,
                        .battery_current_ma = -500,
                        .battery_temp_mc = 25000,
                        .battery_soc_per_mille = 800u,
                        .mppt_valid_mask = 3u,
                        .lcl_trip_mask = 0u,
                        .switch_feedback_mask = TNW_LOAD_ALL,
                        .eps_fault = false};
    s.mppt_mv[0] = 5000;
    s.mppt_mv[1] = 5100;
    s.mppt_ma[0] = 400;
    s.mppt_ma[1] = 380;
    return s;
}

static tnw_eps_outputs eval(tnw_eps_ctx *ctx, tnw_eps_sample *s, uint64_t now) {
    tnw_eps_outputs out;
    TNW_CHECK_U64(tnw_eps_evaluate(ctx, s, now, &out), TNW_OK);
    return out;
}

int main(void) {
    tnw_eps_policy policy;
    sim_policy(&policy);
    TNW_CHECK_U64(tnw_eps_validate_policy(&policy), TNW_OK);

    tnw_eps_policy bad = policy;
    bad.battery_critical_mv = bad.battery_low_mv + 1;
    TNW_CHECK_U64(tnw_eps_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.battery_low_mv = bad.battery_max_mv;
    TNW_CHECK_U64(tnw_eps_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.battery_high_temp_mc = bad.battery_crit_temp_mc;
    TNW_CHECK_U64(tnw_eps_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.battery_low_soc_per_mille = 1001u;
    TNW_CHECK_U64(tnw_eps_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.max_charge_ma = 0;
    TNW_CHECK_U64(tnw_eps_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.nominal_mask |= UINT32_C(1) << 20;
    TNW_CHECK_U64(tnw_eps_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.low_power_mask |= TNW_LOAD_PAYLOAD;
    bad.nominal_mask &= ~TNW_LOAD_PAYLOAD;
    TNW_CHECK_U64(tnw_eps_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.safe_mask = TNW_LOAD_ALL;
    bad.nominal_mask &= ~TNW_LOAD_ADCS;
    TNW_CHECK_U64(tnw_eps_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.max_age = 0;
    TNW_CHECK_U64(tnw_eps_validate_policy(&bad), TNW_ERR_RANGE);
    TNW_CHECK_U64(tnw_eps_validate_policy(NULL), TNW_ERR_INVALID);

    tnw_eps_ctx ctx;
    TNW_CHECK_U64(tnw_eps_init(NULL, &policy), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_eps_init(&ctx, &bad), TNW_ERR_RANGE);
    TNW_CHECK_U64(tnw_eps_init(&ctx, &policy), TNW_OK);

    /* Nominal healthy sample: all candidate masks follow policy, solar
     * power is the signed-safe sum of valid MPPT channel mV*mA values. */
    tnw_eps_sample s = sim_sample(990u);
    tnw_eps_outputs o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.state, TNW_EPS_NOMINAL);
    TNW_CHECK_U64(o.active_faults, 0u);
    TNW_CHECK_U64(o.safe_mask, TNW_LOAD_HK);
    TNW_CHECK_U64(o.low_power_mask, policy.low_power_mask);
    TNW_CHECK_U64(o.nominal_mask, TNW_LOAD_ALL);
    TNW_CHECK_U64(o.emergency_mask, TNW_LOAD_HK);
    TNW_CHECK_U64(o.solar_power_mw, 3938u);

    /* Exact max age is fresh; one tick older is stale and fails all masks. */
    TNW_CHECK_U64(tnw_eps_evaluate(&ctx, &s, 1040u, &o), TNW_OK);
    TNW_CHECK_U64(o.state, TNW_EPS_NOMINAL);
    TNW_CHECK_U64(tnw_eps_evaluate(&ctx, &s, 1041u, &o), TNW_OK);
    TNW_CHECK_U64(o.state, TNW_EPS_SAFE);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_STALE) != 0u);
    TNW_CHECK_U64(o.safe_mask | o.low_power_mask | o.nominal_mask | o.emergency_mask, 0u);

    /* Future sample timestamps are stale. */
    s = sim_sample(1001u);
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.state, TNW_EPS_SAFE);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_STALE) != 0u);

    /* Invalid frame fails safe. */
    s = sim_sample(1000u);
    s.valid = false;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.state, TNW_EPS_SAFE);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_INVALID) != 0u);
    TNW_CHECK_U64(o.nominal_mask, 0u);

    /* Low battery voltage / low SoC / cold / hot map to LOW_POWER. */
    s = sim_sample(1000u);
    s.battery_mv = 9500;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.state, TNW_EPS_LOW_POWER);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_BATTERY_LOW) != 0u);
    s = sim_sample(1000u);
    s.battery_soc_per_mille = 200u;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.state, TNW_EPS_LOW_POWER);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_SOC_LOW) != 0u);
    s = sim_sample(1000u);
    s.battery_temp_mc = -1000;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.state, TNW_EPS_LOW_POWER);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_TEMP_LOW) != 0u);
    s = sim_sample(1000u);
    s.battery_temp_mc = 45000;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.state, TNW_EPS_LOW_POWER);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_TEMP_HIGH) != 0u);

    /* Critical threshold cases map to EMERGENCY. */
    s = sim_sample(1000u);
    s.battery_mv = 8999;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.state, TNW_EPS_EMERGENCY);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_BATTERY_CRITICAL) != 0u);
    s = sim_sample(1000u);
    s.battery_soc_per_mille = 100u;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.state, TNW_EPS_EMERGENCY);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_SOC_CRITICAL) != 0u);
    s = sim_sample(1000u);
    s.battery_temp_mc = 55000;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.state, TNW_EPS_EMERGENCY);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_TEMP_CRITICAL) != 0u);
    s = sim_sample(1000u);
    s.battery_mv = 16801;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.state, TNW_EPS_EMERGENCY);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_OVERVOLTAGE) != 0u);
    s = sim_sample(1000u);
    s.battery_current_ma = 2001;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.state, TNW_EPS_EMERGENCY);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_OVERCURRENT_CHARGE) != 0u);
    s = sim_sample(1000u);
    s.battery_current_ma = -3001;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.state, TNW_EPS_EMERGENCY);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_OVERCURRENT_DISCHARGE) != 0u);
    s.battery_current_ma = INT32_MIN;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.state, TNW_EPS_EMERGENCY);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_OVERCURRENT_DISCHARGE) != 0u);
    s = sim_sample(1000u);
    s.eps_fault = true;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.state, TNW_EPS_EMERGENCY);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_EPS) != 0u);

    /* Out-of-range raw telemetry fails all masks. */
    s = sim_sample(1000u);
    s.battery_mv = -1;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.state, TNW_EPS_SAFE);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_RANGE) != 0u);
    TNW_CHECK_U64(o.nominal_mask | o.low_power_mask | o.safe_mask | o.emergency_mask, 0u);
    s = sim_sample(1000u);
    s.battery_soc_per_mille = 1001u;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_RANGE) != 0u);
    TNW_CHECK_U64(o.nominal_mask, 0u);
    s = sim_sample(1000u);
    s.battery_temp_mc = -20001;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_RANGE) != 0u);
    TNW_CHECK_U64(o.nominal_mask, 0u);

    /* MPPT channel loss/invalid values flag degradation without disabling
     * healthy battery-based state; solar power uses only usable channels and
     * saturates in 32 bits. */
    s = sim_sample(1000u);
    s.mppt_valid_mask = 1u;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.state, TNW_EPS_NOMINAL);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_MPPT) != 0u);
    TNW_CHECK_U64(o.solar_power_mw, 2000u);
    s = sim_sample(1000u);
    s.mppt_mv[1] = -5;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_MPPT) != 0u);
    TNW_CHECK_U64(o.solar_power_mw, 2000u);
    s = sim_sample(1000u);
    s.mppt_mv[0] = INT32_MAX;
    s.mppt_mv[1] = INT32_MAX;
    s.mppt_ma[0] = INT32_MAX;
    s.mppt_ma[1] = INT32_MAX;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.solar_power_mw, UINT32_MAX);

    /* Latching current limiter trip: latch persists across fresh good sample,
     * removes only that load's permit, and reset requires fresh confirmation. */
    s = sim_sample(1000u);
    s.lcl_trip_mask = TNW_LOAD_PAYLOAD;
    o = eval(&ctx, &s, 1000u);
    TNW_CHECK_U64(o.latched_lcl_mask, TNW_LOAD_PAYLOAD);
    TNW_CHECK_U64(o.nominal_mask, TNW_LOAD_ALL & ~TNW_LOAD_PAYLOAD);
    TNW_CHECK((o.active_faults & TNW_EPS_FAULT_LCL) != 0u);
    s = sim_sample(1010u);
    o = eval(&ctx, &s, 1010u);
    TNW_CHECK_U64(o.latched_lcl_mask, TNW_LOAD_PAYLOAD);
    TNW_CHECK_U64(o.nominal_mask, TNW_LOAD_ALL & ~TNW_LOAD_PAYLOAD);
    TNW_CHECK_U64(tnw_eps_reset_lcl(&ctx, TNW_LOAD_PAYLOAD, &s, 1000u, &o), TNW_ERR_STALE);
    s.lcl_trip_mask = TNW_LOAD_PAYLOAD;
    TNW_CHECK_U64(tnw_eps_reset_lcl(&ctx, TNW_LOAD_PAYLOAD, &s, 1010u, &o), TNW_ERR_BUSY);
    s.lcl_trip_mask = 0u;
    s.sample_time = 1020u;
    TNW_CHECK_U64(tnw_eps_reset_lcl(&ctx, TNW_LOAD_PAYLOAD, &s, 1020u, &o), TNW_OK);
    TNW_CHECK_U64(o.latched_lcl_mask, 0u);
    TNW_CHECK_U64(o.nominal_mask, TNW_LOAD_ALL);
    TNW_CHECK_U64(tnw_eps_reset_lcl(&ctx, TNW_LOAD_PAYLOAD, &s, 1020u, &o), TNW_ERR_STATE);
    TNW_CHECK_U64(tnw_eps_reset_lcl(&ctx, 0u, &s, 1020u, &o), TNW_ERR_INVALID);

    TNW_CHECK_U64(tnw_eps_evaluate(NULL, &s, 1020u, &o), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_eps_evaluate(&ctx, NULL, 1020u, &o), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_eps_evaluate(&ctx, &s, 1020u, NULL), TNW_ERR_INVALID);

    return tnw_test_summary("eps");
}
