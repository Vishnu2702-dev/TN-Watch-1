#include "rfos.h"
#include "tnw/tnw_comm.h"
#include "tnw/tnw_eps.h"
#include "tnw/tnw_fence.h"
#include "tnw/tnw_payload.h"
#include "tnw/tnw_sensors.h"
#include "tnw/tnw_supervisor.h"
#include "test_util.h"

typedef struct {
    tnw_fence_ctx fence;
    tnw_sensors_ctx sensors;
    tnw_eps_ctx eps;
    tnw_payload_ctx payload;
    tnw_supervisor_ctx sup;
    tnw_supervisor_policy sup_policy;
    tnw_supervisor_health health;
    tnw_eps_policy eps_policy;
    tnw_payload_policy payload_policy;
    bool failed;
    unsigned steps;
    bool saw_low_power;
    bool recovered_nominal;
    bool payload_roundtrip;
    unsigned telemetry_frames;
    uint64_t payload_desc;
} Mission;

static Mission mission;

static tnw_eps_policy test_eps_policy(void) {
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

static tnw_eps_sample test_eps_sample(uint64_t now) {
    tnw_eps_sample s = {.valid = true,
                        .sample_time = now,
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

static bool update_health_link(uint64_t now) {
    int32_t values[TNW_SENSOR_MAX_AXES] = {0, 0, 0};
    if (tnw_sensors_update(&mission.sensors, TNW_SENSOR_RT_GYRO, now, values, true) != TNW_OK ||
        tnw_sensors_update(&mission.sensors, TNW_SENSOR_MAG_PRIMARY, now, values, true) != TNW_OK) {
        return false;
    }
    tnw_eps_sample sample = test_eps_sample(now);
    tnw_eps_outputs eps_out = {0};
    if (tnw_eps_evaluate(&mission.eps, &sample, now, &eps_out) != TNW_OK) {
        return false;
    }
    mission.health.now = now;
    mission.health.eps = eps_out;
    mission.health.fence_authority = tnw_fence_authority(&mission.fence);
    mission.health.fence_faults = tnw_fence_faults(&mission.fence);
    mission.health.sensors = &mission.sensors;
    mission.health.peer_checkpoint_valid = tnw_fence_peer_valid(&mission.fence);
    return true;
}

static void mission_task(void *arg) {
    (void)arg;
    rf_id timer = 0;
    if (rf_timer(rf_self(), 1u, 2u, 2u, &timer) != RF_OK) {
        mission.failed = true;
        return;
    }
    for (unsigned step = 1u; step <= 6u; ++step) {
        uint32_t bits = 0u;
        if (rf_wait(1u, true, 50u, &bits) != RF_OK || bits != 1u) {
            mission.failed = true;
            break;
        }
        if (rf_beat() != RF_OK) {
            mission.failed = true;
            break;
        }
        uint64_t now = rf_metrics().now;
        if (!update_health_link(now)) {
            mission.failed = true;
            break;
        }
        if (step == 4u) {
            tnw_eps_sample low = test_eps_sample(now);
            low.battery_mv = 9500;
            if (tnw_eps_evaluate(&mission.eps, &low, now, &mission.health.eps) != TNW_OK) {
                mission.failed = true;
                break;
            }
        }
        tnw_supervisor_outputs out = {0};
        if (tnw_supervisor_tick(&mission.sup, &mission.health, &out) != TNW_OK) {
            mission.failed = true;
            break;
        }
        if (step == 1u) {
            if (out.mode != TNW_MODE_NOMINAL || !out.payload_permit ||
                tnw_payload_submit(&mission.payload, now, out.payload_permit, 1u,
                                   TNW_INSTRUMENT_LWIR, 1u, &mission.payload_desc) != TNW_OK) {
                mission.failed = true;
                break;
            }
        } else if (step == 2u) {
            if (out.mode != TNW_MODE_NOMINAL ||
                tnw_payload_complete(&mission.payload, mission.payload_desc, 1u, 500u, true, now,
                                     now) != TNW_OK) {
                mission.failed = true;
                break;
            }
        } else if (step == 3u) {
            if (out.mode != TNW_MODE_NOMINAL ||
                tnw_payload_downlink_done(&mission.payload, mission.payload_desc) != TNW_OK ||
                tnw_payload_credits_used(&mission.payload) != 0u) {
                mission.failed = true;
                break;
            }
            TNW_CHECK_U64(tnw_payload_credits_used(&mission.payload), 0u);
            mission.payload_roundtrip = true;
        } else if (step == 4u) {
            if (out.mode != TNW_MODE_LOW_POWER || out.payload_permit) {
                mission.failed = true;
                break;
            }
            mission.saw_low_power = true;
        } else if (step == 5u) {
            if (out.mode != TNW_MODE_LOW_POWER) {
                mission.failed = true;
                break;
            }
            if (tnw_supervisor_command(&mission.sup, &mission.health, TNW_MODE_NOMINAL, true) !=
                TNW_OK) {
                mission.failed = true;
                break;
            }
            if (tnw_supervisor_tick(&mission.sup, &mission.health, &out) != TNW_OK ||
                out.mode != TNW_MODE_NOMINAL || !out.payload_permit) {
                mission.failed = true;
                break;
            }
            mission.recovered_nominal = true;
        } else if (step == 6u) {
            if (out.mode != TNW_MODE_NOMINAL || !out.payload_permit) {
                mission.failed = true;
                break;
            }
        }

        if (out.mode == TNW_MODE_NOMINAL || out.mode == TNW_MODE_LOW_POWER) {
            tnw_frame frame = {.version = TNW_FRAME_VERSION,
                               .type = (uint8_t)TNW_FRAME_TELEMETRY,
                               .flags = 0u,
                               .sequence = (uint32_t)step,
                               .payload_len = 2u};
            frame.payload[0] = (uint8_t)out.mode;
            frame.payload[1] = (uint8_t)out.load_mask;
            uint8_t wire[TNW_FRAME_MAX_ENCODED];
            size_t wire_len = 0;
            tnw_frame decoded;
            if (tnw_frame_encode(&frame, wire, sizeof wire, &wire_len) != TNW_OK ||
                tnw_frame_decode(wire, wire_len, &decoded) != TNW_OK ||
                decoded.sequence != step || decoded.payload[0] != (uint8_t)out.mode) {
                mission.failed = true;
                break;
            }
            mission.telemetry_frames++;
        }
        mission.steps++;
    }
    (void)rf_cancel(timer);
    (void)rf_beat();
}

int main(void) {
    tnw_sensor_desc catalog[TNW_SENSOR_COUNT];
    for (unsigned i = 0; i < TNW_SENSOR_COUNT; ++i) {
        catalog[i] = (tnw_sensor_desc){
            .axes = 3u, .min_value = -100000, .max_value = 100000, .max_age = 50u};
    }
    TNW_CHECK_U64(tnw_sensors_init(&mission.sensors, catalog), TNW_OK);
    mission.eps_policy = test_eps_policy();
    TNW_CHECK_U64(tnw_eps_init(&mission.eps, &mission.eps_policy), TNW_OK);
    mission.payload_policy = (tnw_payload_policy){
        .max_credits = 2u,
        .max_outstanding = 1u,
        .max_product_bytes = {1000u, 2000u, 4000u},
        .acquisition_timeout = 20u,
    };
    TNW_CHECK_U64(tnw_payload_init(&mission.payload, &mission.payload_policy), TNW_OK);
    TNW_CHECK_U64(tnw_fence_init(&mission.fence, TNW_OBC_A), TNW_OK);
    tnw_arbiter_sample grant = {
        .self_enable = true, .readback_ok = true, .epoch = 7u};
    TNW_CHECK_U64(tnw_fence_update(&mission.fence, &grant), TNW_OK);
    TNW_CHECK(tnw_fence_authority(&mission.fence));

    /* Validate a fresh peer checkpoint for the same epoch/digest. */
    tnw_peer_policy peer = {.expected_epoch = 7u,
                            .now = 0u,
                            .max_age = 100u,
                            .required_health_mask = 1u};
    tnw_checkpoint cp = {.epoch = 7u,
                         .mode = TNW_MODE_SAFE,
                         .cmd_high_water = 1u,
                         .checkpoint_seq = 1u,
                         .capture_time = 0u,
                         .health_flags = 1u};
    for (unsigned i = 0; i < TNW_FW_DIGEST_BYTES; ++i) {
        peer.config_digest[i] = (uint8_t)(0x40u + i);
        cp.config_digest[i] = peer.config_digest[i];
    }
    TNW_CHECK_U64(tnw_fence_accept_peer(&mission.fence, &cp, &peer), TNW_OK);
    TNW_CHECK(tnw_fence_peer_valid(&mission.fence));

    mission.sup_policy.require_peer_checkpoint_nominal = true;
    mission.sup_policy.nominal_sensors.all_mask = UINT32_C(1) << TNW_SENSOR_RT_GYRO;
    mission.sup_policy.nominal_sensors.any_count = 1u;
    mission.sup_policy.nominal_sensors.any_mask[0] =
        (UINT32_C(1) << TNW_SENSOR_MAG_PRIMARY) | (UINT32_C(1) << TNW_SENSOR_MAG_BACKUP);
    TNW_CHECK_U64(tnw_supervisor_init(&mission.sup, &mission.sup_policy), TNW_OK);
    TNW_CHECK_U64(tnw_supervisor_report_selftest(&mission.sup, true), TNW_OK);
    TNW_CHECK(update_health_link(0u));
    tnw_supervisor_outputs out = {0};
    TNW_CHECK_U64(tnw_supervisor_tick(&mission.sup, &mission.health, &out), TNW_OK);
    TNW_CHECK_U64(out.mode, TNW_MODE_SAFE);
    TNW_CHECK_U64(tnw_supervisor_command(&mission.sup, &mission.health, TNW_MODE_NOMINAL, true),
                  TNW_OK);
    TNW_CHECK_U64(tnw_supervisor_tick(&mission.sup, &mission.health, &out), TNW_OK);
    TNW_CHECK_U64(out.mode, TNW_MODE_NOMINAL);
    TNW_CHECK(out.payload_permit);

    TNW_CHECK_U64(rf_init(), TNW_OK);
    rf_id task = 0;
    TNW_CHECK_U64(rf_create(1u, mission_task, NULL, &task), TNW_OK);
    TNW_CHECK_U64(rf_monitor(task, 0u, 5u), TNW_OK);
    unsigned guard = 0u;
    bool tripped = false;
    while (!mission.failed && mission.steps < 6u && guard < 100u) {
        guard++;
        rf_status run = rf_run(32u);
        if (run == RF_TRIP) {
            tripped = true;
            break;
        }
        if (mission.steps >= 6u) {
            break;
        }
        if (rf_advance(1u) != RF_OK) {
            mission.failed = true;
            break;
        }
    }
    TNW_CHECK(!tripped);
    TNW_CHECK(!mission.failed);
    TNW_CHECK(guard < 100u);
    TNW_CHECK_U64(mission.steps, 6u);
    TNW_CHECK_U64(mission.telemetry_frames, 6u);
    TNW_CHECK(mission.saw_low_power);
    TNW_CHECK(mission.recovered_nominal);
    TNW_CHECK(mission.payload_roundtrip);
    rf_stats stats = rf_metrics();
    TNW_CHECK(!stats.inhibited);
    TNW_CHECK_U64(stats.now, 12u);
    TNW_CHECK(stats.switches >= 6u);
    rf_record record;
    TNW_CHECK(rf_fault(0u, &record) == RF_EMPTY);
    /* Let the returned task slot be reaped, then shut down cleanly. */
    (void)rf_run(8u);
    TNW_CHECK_U64(rf_shutdown(), TNW_OK);

    return tnw_test_summary("kernel_integration");
}
