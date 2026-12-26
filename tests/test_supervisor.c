#include "tnw/tnw_supervisor.h"
#include "test_util.h"

typedef struct {
    tnw_sensors_ctx sensors;
    tnw_eps_ctx eps;
    tnw_supervisor_ctx sup;
    tnw_supervisor_policy policy;
    tnw_eps_policy eps_policy;
    tnw_supervisor_health health;
    tnw_supervisor_outputs out;
    bool sensor_fed;
    uint64_t sensor_time;
} Fixture;

static void make_catalog(tnw_sensor_desc *catalog) {
    for (unsigned i = 0; i < TNW_SENSOR_COUNT; ++i) {
        catalog[i] = (tnw_sensor_desc){
            .axes = 3u, .min_value = -100000, .max_value = 100000, .max_age = 50u};
    }
}

static tnw_eps_policy sim_eps_policy(void) {
    return (tnw_eps_policy){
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

static tnw_eps_sample sim_eps_sample(uint64_t t) {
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

static void fixture_init(Fixture *f, bool require_peer) {
    *f = (Fixture){0};
    tnw_sensor_desc catalog[TNW_SENSOR_COUNT];
    make_catalog(catalog);
    TNW_CHECK_U64(tnw_sensors_init(&f->sensors, catalog), TNW_OK);
    f->eps_policy = sim_eps_policy();
    TNW_CHECK_U64(tnw_eps_init(&f->eps, &f->eps_policy), TNW_OK);
    f->policy.require_peer_checkpoint_nominal = require_peer;
    f->policy.nominal_sensors.all_mask = UINT32_C(1) << TNW_SENSOR_RT_GYRO;
    f->policy.nominal_sensors.any_count = 1u;
    f->policy.nominal_sensors.any_mask[0] =
        (UINT32_C(1) << TNW_SENSOR_MAG_PRIMARY) | (UINT32_C(1) << TNW_SENSOR_MAG_BACKUP);
    TNW_CHECK_U64(tnw_supervisor_init(&f->sup, &f->policy), TNW_OK);
}

static void feed_sensors(Fixture *f, uint64_t now) {
    if (f->sensor_fed && now <= f->sensor_time) {
        return;
    }
    int32_t values[TNW_SENSOR_MAX_AXES] = {1, 2, 3};
    TNW_CHECK_U64(tnw_sensors_update(&f->sensors, TNW_SENSOR_RT_GYRO, now, values, true),
                  TNW_OK);
    TNW_CHECK_U64(tnw_sensors_update(&f->sensors, TNW_SENSOR_MAG_PRIMARY, now, values, true),
                  TNW_OK);
    f->sensor_fed = true;
    f->sensor_time = now;
}

static void health_ok(Fixture *f, uint64_t now) {
    feed_sensors(f, now);
    f->health = (tnw_supervisor_health){0};
    f->health.fence_authority = true;
    f->health.sensors = &f->sensors;
    f->health.now = now;
    f->health.peer_checkpoint_valid = true;
    tnw_eps_sample s = sim_eps_sample(now);
    TNW_CHECK_U64(tnw_eps_evaluate(&f->eps, &s, now, &f->health.eps), TNW_OK);
}

static void tick(Fixture *f) {
    TNW_CHECK_U64(tnw_supervisor_tick(&f->sup, &f->health, &f->out), TNW_OK);
}

static void boot_to_safe(Fixture *f, uint64_t now) {
    health_ok(f, now);
    TNW_CHECK_U64(tnw_supervisor_report_selftest(&f->sup, true), TNW_OK);
    tick(f);
    TNW_CHECK_U64(f->out.mode, TNW_MODE_SAFE);
}

static void safe_to_nominal(Fixture *f) {
    TNW_CHECK_U64(tnw_supervisor_command(&f->sup, &f->health, TNW_MODE_NOMINAL, true), TNW_OK);
    tick(f);
    TNW_CHECK_U64(f->out.mode, TNW_MODE_NOMINAL);
}

static void recover_from_emergency(Fixture *f, uint64_t now) {
    TNW_CHECK_U64(tnw_supervisor_command(&f->sup, &f->health, TNW_MODE_RECOVERY, true), TNW_OK);
    tick(f);
    TNW_CHECK_U64(f->out.mode, TNW_MODE_RECOVERY);
    TNW_CHECK(f->out.hazardous_inhibit);
    TNW_CHECK(!f->out.payload_permit);
    TNW_CHECK(f->out.emergency_latched);
    TNW_CHECK_U64(tnw_supervisor_report_selftest(&f->sup, true), TNW_OK);
    health_ok(f, now);
    tick(f);
    TNW_CHECK_U64(f->out.mode, TNW_MODE_SAFE);
    TNW_CHECK(!f->out.emergency_latched);
    TNW_CHECK(f->out.hazardous_inhibit);
    TNW_CHECK(!f->out.payload_permit);
}

int main(void) {
    tnw_supervisor_policy pol = {0};
    TNW_CHECK_U64(tnw_supervisor_policy_validate(&pol), TNW_OK);
    pol.nominal_sensors.all_mask = UINT32_C(1) << TNW_SENSOR_COUNT;
    TNW_CHECK_U64(tnw_supervisor_policy_validate(&pol), TNW_ERR_RANGE);
    TNW_CHECK_U64(tnw_supervisor_policy_validate(NULL), TNW_ERR_INVALID);

    Fixture f;
    fixture_init(&f, true);

    /* Boot: selftest gate, outputs inhibited until safe release. */
    health_ok(&f, 100u);
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_BOOT);
    TNW_CHECK_U64(f.out.load_mask, TNW_LOAD_HK);
    TNW_CHECK(f.out.hazardous_inhibit);
    TNW_CHECK(!f.out.payload_permit);
    TNW_CHECK((f.out.fault_flags & TNW_SUP_FAULT_SELFTEST) != 0u);
    TNW_CHECK_U64(f.sup.mode, TNW_MODE_BOOT);
    TNW_CHECK_U64(tnw_supervisor_command(&f.sup, &f.health, TNW_MODE_NOMINAL, true),
                  TNW_ERR_STATE);
    TNW_CHECK_U64(tnw_supervisor_report_selftest(&f.sup, true), TNW_OK);
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_SAFE);
    TNW_CHECK_U64(f.out.load_mask, TNW_LOAD_HK);
    TNW_CHECK_U64(f.out.fault_flags, 0u);
    TNW_CHECK(!f.out.payload_permit);
    TNW_CHECK(f.out.sensor_gate_ok);

    /* No auto-release; authorised command required. */
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_SAFE);
    TNW_CHECK_U64(tnw_supervisor_command(&f.sup, &f.health, TNW_MODE_NOMINAL, false),
                  TNW_ERR_DENIED);
    TNW_CHECK_U64(f.sup.mode, TNW_MODE_SAFE);
    TNW_CHECK_U64(tnw_supervisor_command(&f.sup, &f.health, TNW_MODE_NOMINAL, true), TNW_OK);
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_NOMINAL);
    TNW_CHECK_U64(f.out.load_mask, TNW_LOAD_ALL);
    TNW_CHECK(f.out.payload_permit);
    TNW_CHECK(!f.out.hazardous_inhibit);
    TNW_CHECK_U64(f.out.fault_flags, 0u);

    /* Sensor fault downgrades immediately and needs a fresh command to
     * release again; command handoff to SAFE works and is authorised. */
    health_ok(&f, 110u);
    int32_t fault_values[TNW_SENSOR_MAX_AXES] = {0, 0, 0};
    TNW_CHECK_U64(tnw_sensors_update(&f.sensors, TNW_SENSOR_RT_GYRO, 111u, fault_values, false),
                  TNW_OK);
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_SAFE);
    TNW_CHECK(!f.out.payload_permit);
    TNW_CHECK_U64(f.out.load_mask, TNW_LOAD_HK);
    TNW_CHECK((f.out.fault_flags & TNW_SUP_FAULT_SENSOR) != 0u);
    TNW_CHECK(!f.out.sensor_gate_ok);
    TNW_CHECK_U64(tnw_supervisor_command(&f.sup, &f.health, TNW_MODE_NOMINAL, true),
                  TNW_ERR_DENIED);
    health_ok(&f, 120u);
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_SAFE);
    safe_to_nominal(&f);

    /* EPS low-power auto-downgrade; no automatic return to nominal. */
    health_ok(&f, 130u);
    tnw_eps_sample low = sim_eps_sample(130u);
    low.battery_mv = 9500;
    TNW_CHECK_U64(tnw_eps_evaluate(&f.eps, &low, 130u, &f.health.eps), TNW_OK);
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_LOW_POWER);
    TNW_CHECK_U64(f.out.load_mask, f.eps_policy.low_power_mask);
    TNW_CHECK(!f.out.payload_permit);
    TNW_CHECK(f.out.hazardous_inhibit);
    TNW_CHECK((f.out.fault_flags & TNW_SUP_FAULT_EPS) != 0u);
    health_ok(&f, 140u);
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_LOW_POWER);
    TNW_CHECK_U64(f.out.load_mask, f.eps_policy.low_power_mask);
    safe_to_nominal(&f);

    /* EPS emergency latches; recovery needs authorisation, fresh selftest and
     * healthy inputs, then lands in SAFE and requires a new nominal command. */
    health_ok(&f, 150u);
    tnw_eps_sample critical = sim_eps_sample(150u);
    critical.battery_mv = 8500;
    TNW_CHECK_U64(tnw_eps_evaluate(&f.eps, &critical, 150u, &f.health.eps), TNW_OK);
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_EMERGENCY);
    TNW_CHECK(f.out.emergency_latched);
    TNW_CHECK_U64(f.out.load_mask, f.eps_policy.emergency_mask);
    TNW_CHECK(!f.out.payload_permit);
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_EMERGENCY);
    TNW_CHECK_U64(tnw_supervisor_command(&f.sup, &f.health, TNW_MODE_SAFE, true),
                  TNW_ERR_STATE);
    TNW_CHECK_U64(tnw_supervisor_command(&f.sup, &f.health, TNW_MODE_RECOVERY, false),
                  TNW_ERR_DENIED);
    recover_from_emergency(&f, 160u);
    safe_to_nominal(&f);

    /* Fence fault enters emergency and removes all load candidates when the
     * arbiter no longer reports authority. */
    health_ok(&f, 170u);
    f.health.fence_authority = false;
    f.health.fence_faults = TNW_FENCE_FAULT_AMBIGUOUS;
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_EMERGENCY);
    TNW_CHECK_U64(f.out.load_mask, 0u);
    TNW_CHECK(!f.out.payload_permit);
    TNW_CHECK((f.out.fault_flags & TNW_SUP_FAULT_FENCE) != 0u);
    recover_from_emergency(&f, 180u);
    safe_to_nominal(&f);

    /* Authority loss without a latched fence fault drops to SAFE and inhibits
     * loads; peer checkpoint and sensors are still healthy. */
    health_ok(&f, 190u);
    f.health.fence_authority = false;
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_SAFE);
    TNW_CHECK_U64(f.out.load_mask, 0u);
    TNW_CHECK(!f.out.payload_permit);
    TNW_CHECK((f.out.fault_flags & TNW_SUP_FAULT_FENCE) != 0u);
    health_ok(&f, 200u);
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_SAFE);
    TNW_CHECK_U64(f.out.load_mask, TNW_LOAD_HK);
    safe_to_nominal(&f);

    /* Missing peer checkpoint when policy requires it blocks nominal. */
    health_ok(&f, 210u);
    f.health.peer_checkpoint_valid = false;
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_SAFE);
    TNW_CHECK(!f.out.payload_permit);
    TNW_CHECK((f.out.fault_flags & TNW_SUP_FAULT_PEER) != 0u);
    TNW_CHECK_U64(tnw_supervisor_command(&f.sup, &f.health, TNW_MODE_NOMINAL, true),
                  TNW_ERR_DENIED);
    health_ok(&f, 220u);
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_SAFE);
    safe_to_nominal(&f);

    /* Stale EPS telemetry gives zero load candidates and downgrades to SAFE. */
    health_ok(&f, 230u);
    tnw_eps_sample stale = sim_eps_sample(100u);
    TNW_CHECK_U64(tnw_eps_evaluate(&f.eps, &stale, 230u, &f.health.eps), TNW_OK);
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_SAFE);
    TNW_CHECK_U64(f.out.load_mask, 0u);
    TNW_CHECK(!f.out.payload_permit);
    TNW_CHECK((f.out.fault_flags & TNW_SUP_FAULT_EPS) != 0u);
    health_ok(&f, 240u);
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_SAFE);
    safe_to_nominal(&f);

    /* A selftest failure immediately latches emergency even from nominal. */
    TNW_CHECK_U64(tnw_supervisor_report_selftest(&f.sup, false), TNW_OK);
    tick(&f);
    TNW_CHECK_U64(f.out.mode, TNW_MODE_EMERGENCY);
    TNW_CHECK(f.out.emergency_latched);
    TNW_CHECK_U64(f.out.load_mask, f.eps_policy.emergency_mask);
    TNW_CHECK((f.out.fault_flags & TNW_SUP_FAULT_SELFTEST) != 0u);
    TNW_CHECK((f.out.fault_flags & TNW_SUP_FAULT_EMERGENCY_LATCHED) != 0u);

    /* Explicit SAFE command paths and invalid targets. */
    Fixture g;
    fixture_init(&g, false);
    boot_to_safe(&g, 100u);
    TNW_CHECK_U64(tnw_supervisor_command(&g.sup, &g.health, TNW_MODE_SAFE, true), TNW_OK);
    TNW_CHECK_U64(tnw_supervisor_command(&g.sup, &g.health, TNW_MODE_NOMINAL, true), TNW_OK);
    tick(&g);
    TNW_CHECK_U64(g.out.mode, TNW_MODE_NOMINAL);
    TNW_CHECK_U64(tnw_supervisor_command(&g.sup, &g.health, TNW_MODE_SAFE, false),
                  TNW_ERR_DENIED);
    TNW_CHECK_U64(tnw_supervisor_command(&g.sup, &g.health, TNW_MODE_SAFE, true), TNW_OK);
    tick(&g);
    TNW_CHECK_U64(g.out.mode, TNW_MODE_SAFE);
    TNW_CHECK(!g.out.payload_permit);
    TNW_CHECK_U64(tnw_supervisor_command(&g.sup, &g.health, TNW_MODE_BOOT, true),
                  TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_supervisor_command(&g.sup, &g.health, TNW_MODE_EMERGENCY, true),
                  TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_supervisor_command(&g.sup, &g.health, TNW_MODE_LOW_POWER, true),
                  TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_supervisor_command(&g.sup, &g.health, TNW_MODE_RECOVERY, true),
                  TNW_ERR_STATE);

    /* require_peer_checkpoint=false allows nominal with peer checkpoint
     * unavailable; peer flag must not add a PEER fault. */
    TNW_CHECK_U64(tnw_supervisor_command(&g.sup, &g.health, TNW_MODE_NOMINAL, true), TNW_OK);
    tick(&g);
    TNW_CHECK_U64(g.out.mode, TNW_MODE_NOMINAL);
    g.health.peer_checkpoint_valid = false;
    tick(&g);
    TNW_CHECK_U64(g.out.mode, TNW_MODE_NOMINAL);
    TNW_CHECK(g.out.payload_permit);
    TNW_CHECK((g.out.fault_flags & TNW_SUP_FAULT_PEER) == 0u);

    /* If EPS nominal policy excludes payload power, nominal mode still denies
     * payload permit. */
    Fixture h;
    fixture_init(&h, true);
    h.eps_policy.nominal_mask = TNW_LOAD_ALL & ~TNW_LOAD_PAYLOAD;
    TNW_CHECK_U64(tnw_eps_init(&h.eps, &h.eps_policy), TNW_OK);
    boot_to_safe(&h, 100u);
    safe_to_nominal(&h);
    TNW_CHECK_U64(h.out.mode, TNW_MODE_NOMINAL);
    TNW_CHECK(!h.out.payload_permit);
    TNW_CHECK_U64(h.out.load_mask, TNW_LOAD_ALL & ~TNW_LOAD_PAYLOAD);

    /* API argument checks. */
    TNW_CHECK_U64(tnw_supervisor_init(NULL, &f.policy), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_supervisor_init(&f.sup, NULL), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_supervisor_tick(NULL, &f.health, &f.out), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_supervisor_tick(&f.sup, NULL, &f.out), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_supervisor_tick(&f.sup, &f.health, NULL), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_supervisor_report_selftest(NULL, true), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_supervisor_command(NULL, &f.health, TNW_MODE_SAFE, true),
                  TNW_ERR_INVALID);

    return tnw_test_summary("supervisor");
}
