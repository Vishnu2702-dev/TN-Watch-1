#include "sf2.h"

#include "rfos.h"
#include "tnw/tnw_comm.h"
#include "tnw/tnw_crc32.h"
#include "tnw/tnw_eps.h"
#include "tnw/tnw_fence.h"
#include "tnw/tnw_payload.h"
#include "tnw/tnw_sensors.h"
#include "tnw/tnw_supervisor.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Declaration of the freestanding helpers implemented in runtime.c. */
void *memcpy(void *dst, const void *src, size_t count);
void *memset(void *dst, int value, size_t count);
void *memmove(void *dst, const void *src, size_t count);
int memcmp(const void *lhs, const void *rhs, size_t count);

/* Target-side boot self-test for the QEMU emcraft-sf2 Cortex-M3 development
 * image.  Every threshold, policy and catalog below is synthetic development
 * data, not a mission or hardware limit.  This transcript is emulator
 * development evidence only and closes no flight requirement. */

static uint32_t g_checks;
static uint32_t g_failures;
static uint32_t g_phase;
static const char *g_phase_name;

/* .data initialisation and .bss zeroing probes (copied/cleared by startup.S). */
static volatile uint32_t g_data_probe = UINT32_C(0x13579BDF);
static volatile uint32_t g_bss_probe[4];
static char g_rr_log[8];

static void check(bool ok, const char *expr, uint32_t line) {
    g_checks++;
    if (!ok) {
        g_failures++;
        sf2_console_puts("  CHECK FAIL line ");
        sf2_console_u32(line);
        sf2_console_puts(": ");
        sf2_console_puts(expr);
        sf2_console_puts("\n");
    }
}

static void check_u64(uint64_t actual, uint64_t expected, const char *expr, uint32_t line) {
    g_checks++;
    if (actual != expected) {
        g_failures++;
        sf2_console_puts("  CHECK FAIL line ");
        sf2_console_u32(line);
        sf2_console_puts(": ");
        sf2_console_puts(expr);
        sf2_console_puts(" got=");
        sf2_console_hex32((uint32_t)(actual >> 32));
        sf2_console_puts(":");
        sf2_console_hex32((uint32_t)actual);
        sf2_console_puts(" expected=");
        sf2_console_hex32((uint32_t)(expected >> 32));
        sf2_console_puts(":");
        sf2_console_hex32((uint32_t)expected);
        sf2_console_puts("\n");
    }
}

#define CHECK(expr) check(!!(expr), #expr, (uint32_t)__LINE__)
#define CHECK_U64(actual, expected)                                                                \
    check_u64((uint64_t)(actual), (uint64_t)(expected), #actual, (uint32_t)__LINE__)

static uint32_t phase_begin(const char *name) {
    g_phase++;
    g_phase_name = name;
    return g_failures;
}

static void phase_end(uint32_t failures_before) {
    sf2_console_puts("phase ");
    sf2_console_u32(g_phase);
    sf2_console_puts(": ");
    sf2_console_puts(g_phase_name);
    if (g_failures == failures_before) {
        sf2_console_puts(" PASS\n");
    } else {
        sf2_console_puts(" FAIL\n");
    }
}

/* Wait for SysTick interrupt increments with a bounded spin guard.  This is
 * an emulator-only wait; it is not a timing or deadline measurement. */
static bool wait_systick(uint32_t count) {
    uint32_t start = sf2_systick_irqs;
    uint32_t guard = 0u;
    while ((uint32_t)(sf2_systick_irqs - start) < count) {
        guard++;
        if (guard > UINT32_C(100000000)) {
            return false;
        }
    }
    return true;
}

/* Advance simulated kernel time by one tick per observed SysTick interrupt.
 * Kernel time never advances from the interrupt handler itself. */
static bool advance_kernel_one(void) {
    if (!wait_systick(1u)) {
        return false;
    }
    return rf_advance(1u) == RF_OK;
}

/* ---------------------------------------------------------------- phase 1 */
static void phase_runtime(void) {
    uint32_t before = phase_begin("runtime, .data/.bss and CRC-32");
    CHECK_U64(g_data_probe, UINT32_C(0x13579BDF));
    CHECK_U64(g_bss_probe[0], 0u);
    CHECK_U64(g_bss_probe[3], 0u);
    CHECK_U64(tnw_crc32("123456789", 9u), UINT32_C(0xCBF43926));

    uint8_t overlap[8] = {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u};
    (void)memmove(&overlap[1], &overlap[0], 7u);
    CHECK_U64(overlap[0], 1u);
    CHECK_U64(overlap[1], 1u);
    CHECK_U64(overlap[7], 7u);
    (void)memset(overlap, 0xAA, sizeof overlap);
    CHECK_U64(overlap[0], 0xAA);
    CHECK_U64(overlap[7], 0xAA);
    uint8_t copy[8];
    (void)memcpy(copy, overlap, sizeof copy);
    CHECK(memcmp(copy, overlap, sizeof copy) == 0);
    phase_end(before);
}

/* ---------------------------------------------------------------- phase 2 */
static void phase_systick(void) {
    uint32_t before = phase_begin("SysTick timer interrupt delivery");
    uint32_t start = sf2_systick_irqs;
    CHECK(wait_systick(4u));
    CHECK((uint32_t)(sf2_systick_irqs - start) >= 4u);
    CHECK_U64(sf2_unexpected_irqs, 0u);
    phase_end(before);
}

/* ---------------------------------------------------------------- phase 3 */
static uint32_t g_rr_len;
static uint32_t g_rr_fail;

static void rr_entry(void *arg) {
    const char *seq = arg;
    for (unsigned i = 0u; i < 3u; ++i) {
        if (g_rr_len < (uint32_t)sizeof g_rr_log) {
            g_rr_log[g_rr_len++] = seq[i];
        } else {
            g_rr_fail = 1u;
        }
        if (i < 2u && rf_yield() != RF_OK) {
            g_rr_fail = 1u;
        }
    }
}

static void phase_kernel(void) {
    uint32_t before = phase_begin("R-FOS round-robin dispatch, yield and context switch");
    g_rr_len = 0u;
    g_rr_fail = 0u;
    g_rr_log[0] = '\0';
    CHECK_U64(rf_init(), RF_OK);
    rf_id a = 0;
    rf_id b = 0;
    CHECK_U64(rf_create(1u, rr_entry, (void *)"ABC", &a), RF_OK);
    CHECK_U64(rf_create(1u, rr_entry, (void *)"abc", &b), RF_OK);
    for (unsigned guard = 0u; guard < 8u && g_rr_len < 6u; ++guard) {
        rf_status run = rf_run(16u);
        if (run == RF_TRIP) {
            break;
        }
    }
    CHECK_U64(g_rr_fail, 0u);
    CHECK_U64(g_rr_len, 6u);
    CHECK(memcmp(g_rr_log, "AaBbCc", 6u) == 0);
    rf_stats stats = rf_metrics();
    CHECK_U64(stats.switches, 6u);
    CHECK_U64(stats.now, 0u);
    CHECK(!stats.inhibited);
    CHECK_U64(rf_shutdown(), RF_OK);
    phase_end(before);
}

/* ---------------------------------------------------------------- phase 4 */
static void fill_checkpoint(tnw_checkpoint *cp) {
    *cp = (tnw_checkpoint){.epoch = 7u,
                           .mode = 2u,
                           .cmd_high_water = 42u,
                           .checkpoint_seq = 9u,
                           .capture_time = 1000u,
                           .health_flags = UINT32_C(0x5)};
    for (unsigned i = 0u; i < TNW_FW_DIGEST_BYTES; ++i) {
        cp->config_digest[i] = (uint8_t)(0xA0u + i);
    }
}

static void peer_policy(tnw_peer_policy *policy) {
    *policy = (tnw_peer_policy){.expected_epoch = 7u,
                                .now = 1050u,
                                .max_age = 100u,
                                .required_health_mask = UINT32_C(0x1)};
    for (unsigned i = 0u; i < TNW_FW_DIGEST_BYTES; ++i) {
        policy->config_digest[i] = (uint8_t)(0xA0u + i);
    }
}

static void phase_fence(void) {
    uint32_t before = phase_begin("OBC fencing and peer checkpoint validation");
    tnw_fence_ctx fence;
    CHECK_U64(tnw_fence_init(&fence, TNW_OBC_A), TNW_OK);
    CHECK(!tnw_fence_authority(&fence));
    tnw_arbiter_sample quiet = {.readback_ok = true, .epoch = 1u};
    CHECK_U64(tnw_fence_update(&fence, &quiet), TNW_OK);
    CHECK(!tnw_fence_authority(&fence));
    tnw_arbiter_sample self = {.self_enable = true, .readback_ok = true, .epoch = 1u};
    CHECK_U64(tnw_fence_update(&fence, &self), TNW_OK);
    CHECK(tnw_fence_authority(&fence));
    CHECK_U64(tnw_fence_epoch(&fence), 1u);
    tnw_arbiter_sample peer = {.peer_enable = true, .readback_ok = true, .epoch = 2u};
    CHECK_U64(tnw_fence_update(&fence, &peer), TNW_OK);
    CHECK(!tnw_fence_authority(&fence));
    tnw_arbiter_sample regressed = {.self_enable = true, .readback_ok = true, .epoch = 1u};
    CHECK_U64(tnw_fence_update(&fence, &regressed), TNW_ERR_STATE);
    CHECK_U64(tnw_fence_faults(&fence), TNW_FENCE_FAULT_EPOCH);
    CHECK(!tnw_fence_authority(&fence));

    CHECK_U64(tnw_fence_init(&fence, TNW_OBC_B), TNW_OK);
    tnw_arbiter_sample both = {
        .self_enable = true, .peer_enable = true, .readback_ok = true, .epoch = 4u};
    CHECK_U64(tnw_fence_update(&fence, &both), TNW_ERR_STATE);
    CHECK_U64(tnw_fence_faults(&fence), TNW_FENCE_FAULT_AMBIGUOUS);

    CHECK_U64(tnw_fence_init(&fence, TNW_OBC_A), TNW_OK);
    tnw_arbiter_sample no_readback = {.self_enable = true, .readback_ok = false, .epoch = 5u};
    CHECK_U64(tnw_fence_update(&fence, &no_readback), TNW_ERR_STATE);
    CHECK_U64(tnw_fence_faults(&fence), TNW_FENCE_FAULT_READBACK);

    CHECK_U64(tnw_fence_init(&fence, TNW_OBC_A), TNW_OK);
    tnw_arbiter_sample arb_fault = {
        .self_enable = true, .readback_ok = true, .arbiter_fault = true, .epoch = 6u};
    CHECK_U64(tnw_fence_update(&fence, &arb_fault), TNW_ERR_STATE);
    CHECK_U64(tnw_fence_faults(&fence), TNW_FENCE_FAULT_ARBITER);

    tnw_checkpoint cp;
    fill_checkpoint(&cp);
    uint8_t encoded[TNW_CHECKPOINT_ENCODED_SIZE];
    CHECK_U64(tnw_checkpoint_encode(&cp, encoded), TNW_OK);
    tnw_checkpoint decoded;
    CHECK_U64(tnw_checkpoint_decode(encoded, &decoded), TNW_OK);
    CHECK_U64(decoded.epoch, cp.epoch);
    CHECK_U64(decoded.cmd_high_water, cp.cmd_high_water);
    CHECK_U64(decoded.checkpoint_seq, cp.checkpoint_seq);
    CHECK_U64(decoded.capture_time, cp.capture_time);
    CHECK_U64(decoded.health_flags, cp.health_flags);
    CHECK_U64(decoded.config_digest[0], cp.config_digest[0]);
    for (unsigned i = 0u; i < TNW_CHECKPOINT_ENCODED_SIZE; ++i) {
        uint8_t bad[TNW_CHECKPOINT_ENCODED_SIZE];
        (void)memcpy(bad, encoded, sizeof bad);
        bad[i] = (uint8_t)(bad[i] ^ 0x01u);
        CHECK_U64(tnw_checkpoint_decode(bad, &decoded), TNW_ERR_CORRUPT);
    }

    tnw_peer_policy policy;
    peer_policy(&policy);
    CHECK_U64(tnw_checkpoint_validate(&cp, &policy), TNW_OK);
    peer_policy(&policy);
    policy.expected_epoch = 8u;
    CHECK_U64(tnw_checkpoint_validate(&cp, &policy), TNW_ERR_STALE);
    peer_policy(&policy);
    policy.now = cp.capture_time + 101u;
    CHECK_U64(tnw_checkpoint_validate(&cp, &policy), TNW_ERR_STALE);
    peer_policy(&policy);
    policy.config_digest[3] = (uint8_t)(policy.config_digest[3] ^ 0x80u);
    CHECK_U64(tnw_checkpoint_validate(&cp, &policy), TNW_ERR_DENIED);
    peer_policy(&policy);
    policy.required_health_mask = UINT32_C(0x2);
    CHECK_U64(tnw_checkpoint_validate(&cp, &policy), TNW_ERR_DENIED);

    peer_policy(&policy);
    CHECK_U64(tnw_fence_init(&fence, TNW_OBC_A), TNW_OK);
    CHECK(!tnw_fence_peer_valid(&fence));
    CHECK_U64(tnw_fence_accept_peer(&fence, &cp, &policy), TNW_OK);
    CHECK(tnw_fence_peer_valid(&fence));
    CHECK_U64(tnw_fence_accept_peer(&fence, &cp, &policy), TNW_ERR_STALE);
    CHECK(!tnw_fence_peer_valid(&fence));
    tnw_checkpoint next = cp;
    next.checkpoint_seq = cp.checkpoint_seq + 1u;
    next.cmd_high_water = cp.cmd_high_water + 1u;
    CHECK_U64(tnw_fence_accept_peer(&fence, &next, &policy), TNW_OK);
    tnw_checkpoint lower_water = next;
    lower_water.checkpoint_seq = next.checkpoint_seq + 1u;
    lower_water.cmd_high_water = next.cmd_high_water - 1u;
    CHECK_U64(tnw_fence_accept_peer(&fence, &lower_water, &policy), TNW_ERR_STALE);
    tnw_checkpoint lower_epoch = cp;
    lower_epoch.epoch = 6u;
    CHECK_U64(tnw_fence_accept_peer(&fence, &lower_epoch, &policy), TNW_ERR_STALE);
    phase_end(before);
}

/* ---------------------------------------------------------------- phase 5 */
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

static tnw_eps_sample test_eps_sample(uint64_t t) {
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

static void phase_eps(void) {
    uint32_t before = phase_begin("EPS policy evaluation and latching current limiter model");
    tnw_eps_policy policy = test_eps_policy();
    CHECK_U64(tnw_eps_validate_policy(&policy), TNW_OK);
    tnw_eps_policy bad = policy;
    bad.battery_critical_mv = bad.battery_low_mv + 1;
    CHECK_U64(tnw_eps_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.low_power_mask |= TNW_LOAD_PAYLOAD;
    bad.nominal_mask &= ~TNW_LOAD_PAYLOAD;
    CHECK_U64(tnw_eps_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.max_age = 0u;
    CHECK_U64(tnw_eps_validate_policy(&bad), TNW_ERR_RANGE);
    CHECK_U64(tnw_eps_validate_policy(NULL), TNW_ERR_INVALID);

    tnw_eps_ctx ctx;
    tnw_eps_outputs out;
    CHECK_U64(tnw_eps_init(&ctx, &policy), TNW_OK);
    tnw_eps_sample s = test_eps_sample(1000u);
    CHECK_U64(tnw_eps_evaluate(&ctx, &s, 1000u, &out), TNW_OK);
    CHECK_U64(out.state, TNW_EPS_NOMINAL);
    CHECK_U64(out.active_faults, 0u);
    CHECK_U64(out.nominal_mask, TNW_LOAD_ALL);
    CHECK_U64(out.solar_power_mw, 3938u);

    CHECK_U64(tnw_eps_evaluate(&ctx, &s, 1051u, &out), TNW_OK);
    CHECK_U64(out.state, TNW_EPS_SAFE);
    CHECK((out.active_faults & TNW_EPS_FAULT_STALE) != 0u);
    CHECK_U64(out.safe_mask | out.low_power_mask | out.nominal_mask | out.emergency_mask, 0u);

    tnw_eps_sample low = test_eps_sample(1010u);
    low.battery_mv = 9500;
    CHECK_U64(tnw_eps_evaluate(&ctx, &low, 1010u, &out), TNW_OK);
    CHECK_U64(out.state, TNW_EPS_LOW_POWER);
    CHECK((out.active_faults & TNW_EPS_FAULT_BATTERY_LOW) != 0u);

    tnw_eps_sample critical = test_eps_sample(1020u);
    critical.battery_mv = 8500;
    CHECK_U64(tnw_eps_evaluate(&ctx, &critical, 1020u, &out), TNW_OK);
    CHECK_U64(out.state, TNW_EPS_EMERGENCY);
    CHECK((out.active_faults & TNW_EPS_FAULT_BATTERY_CRITICAL) != 0u);

    tnw_eps_sample trip = test_eps_sample(1030u);
    trip.lcl_trip_mask = TNW_LOAD_PAYLOAD;
    CHECK_U64(tnw_eps_evaluate(&ctx, &trip, 1030u, &out), TNW_OK);
    CHECK_U64(out.latched_lcl_mask, TNW_LOAD_PAYLOAD);
    CHECK_U64(out.nominal_mask, TNW_LOAD_ALL & ~TNW_LOAD_PAYLOAD);
    CHECK((out.active_faults & TNW_EPS_FAULT_LCL) != 0u);

    tnw_eps_sample good = test_eps_sample(1040u);
    CHECK_U64(tnw_eps_evaluate(&ctx, &good, 1040u, &out), TNW_OK);
    CHECK_U64(out.latched_lcl_mask, TNW_LOAD_PAYLOAD);
    CHECK_U64(out.nominal_mask, TNW_LOAD_ALL & ~TNW_LOAD_PAYLOAD);
    CHECK_U64(tnw_eps_reset_lcl(&ctx, TNW_LOAD_PAYLOAD, &good, 1040u, &out), TNW_OK);
    CHECK_U64(out.latched_lcl_mask, 0u);
    CHECK_U64(out.nominal_mask, TNW_LOAD_ALL);
    CHECK_U64(tnw_eps_reset_lcl(&ctx, TNW_LOAD_PAYLOAD, &good, 1040u, &out), TNW_ERR_STATE);
    phase_end(before);
}

/* ---------------------------------------------------------------- phase 6 */
static tnw_sensor_desc g_catalog[TNW_SENSOR_COUNT];

static void make_catalog(void) {
    for (unsigned i = 0u; i < (unsigned)TNW_SENSOR_COUNT; ++i) {
        g_catalog[i] = (tnw_sensor_desc){
            .axes = 3u, .min_value = -100000, .max_value = 100000, .max_age = 50u};
    }
    g_catalog[TNW_SENSOR_GNSS].axes = 1u;
    g_catalog[TNW_SENSOR_UV_DOSIMETER].axes = 1u;
}

static void phase_sensors(void) {
    uint32_t before = phase_begin("22-channel sensor validation and health gate model");
    make_catalog();
    tnw_sensor_gate gate = {0};
    CHECK_U64(tnw_sensor_gate_validate(&gate), TNW_OK);
    gate.all_mask = UINT32_C(1) << TNW_SENSOR_COUNT;
    CHECK_U64(tnw_sensor_gate_validate(&gate), TNW_ERR_RANGE);

    tnw_sensors_ctx ctx;
    CHECK_U64(tnw_sensors_init(&ctx, g_catalog), TNW_OK);
    CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_RT_GYRO, 100u), TNW_SENSOR_UNKNOWN);

    int32_t values[TNW_SENSOR_MAX_AXES] = {1, -2, 3};
    CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_RT_GYRO, 100u, values, true), TNW_OK);
    CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_MAG_PRIMARY, 100u, values, true), TNW_OK);
    CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_MAG_BACKUP, 100u, values, true), TNW_OK);
    CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_RT_GYRO, 150u), TNW_SENSOR_OK);
    CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_RT_GYRO, 151u), TNW_SENSOR_STALE);

    tnw_sensor_gate nom = {0};
    nom.all_mask = UINT32_C(1) << TNW_SENSOR_RT_GYRO;
    nom.any_count = 1u;
    nom.any_mask[0] =
        (UINT32_C(1) << TNW_SENSOR_MAG_PRIMARY) | (UINT32_C(1) << TNW_SENSOR_MAG_BACKUP);
    CHECK_U64(tnw_sensors_check(&ctx, 150u, &nom), TNW_OK);
    CHECK_U64(tnw_sensors_check(&ctx, 151u, &nom), TNW_ERR_DENIED);

    CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_RT_GYRO, 150u, values, true), TNW_OK);
    CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_RT_GYRO, 150u, values, true), TNW_ERR_STALE);
    CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_MAG_PRIMARY, 150u, values, false), TNW_OK);
    CHECK_U64(tnw_sensors_check(&ctx, 150u, &nom), TNW_OK);
    CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_MAG_BACKUP, 150u, values, false), TNW_OK);
    CHECK_U64(tnw_sensors_check(&ctx, 150u, &nom), TNW_ERR_DENIED);
    CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_MAG_PRIMARY, 151u, values, true), TNW_OK);
    CHECK_U64(tnw_sensors_check(&ctx, 151u, &nom), TNW_OK);

    int32_t out_of_range[TNW_SENSOR_MAX_AXES] = {4, 5, 100001};
    CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_STAR_TRACKER, 151u, out_of_range, true),
              TNW_ERR_RANGE);
    CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_STAR_TRACKER, 151u), TNW_SENSOR_FAULT);
    int32_t in_range[TNW_SENSOR_MAX_AXES] = {4, 5, 6};
    CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_STAR_TRACKER, 152u, in_range, true), TNW_OK);
    CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_STAR_TRACKER, 152u), TNW_SENSOR_OK);
    CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_GNSS, 100u, out_of_range, true), TNW_OK);
    CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_GNSS, 100u), TNW_SENSOR_OK);
    CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_COUNT, 100u, values, true), TNW_ERR_INVALID);
    phase_end(before);
}

/* ---------------------------------------------------------------- phase 7 */
static void phase_payload(void) {
    uint32_t before = phase_begin("payload descriptor credits, quarantine and timeout model");
    tnw_payload_policy policy = (tnw_payload_policy){
        .max_credits = 3u,
        .max_outstanding = 2u,
        .max_product_bytes = {1000u, 2000u, 4000u},
        .acquisition_timeout = 100u,
    };
    CHECK_U64(tnw_payload_validate_policy(&policy), TNW_OK);
    tnw_payload_policy bad = policy;
    bad.max_credits = 0u;
    CHECK_U64(tnw_payload_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.max_outstanding = bad.max_credits + 1u;
    CHECK_U64(tnw_payload_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.max_product_bytes[TNW_INSTRUMENT_LWIR] = 0u;
    CHECK_U64(tnw_payload_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.acquisition_timeout = 0u;
    CHECK_U64(tnw_payload_validate_policy(&bad), TNW_ERR_RANGE);

    tnw_payload_ctx ctx;
    CHECK_U64(tnw_payload_init(&ctx, &policy), TNW_OK);
    uint64_t desc = 0u;
    CHECK_U64(tnw_payload_submit(&ctx, 10u, false, 1u, TNW_INSTRUMENT_LWIR, 1u, &desc),
              TNW_ERR_DENIED);
    CHECK_U64(tnw_payload_credits_used(&ctx), 0u);
    CHECK_U64(tnw_payload_submit(&ctx, 10u, true, 1u, TNW_INSTRUMENT_LWIR, 7u, &desc), TNW_OK);
    CHECK_U64(desc, 1u);
    uint64_t duplicate = 0u;
    CHECK_U64(tnw_payload_submit(&ctx, 11u, true, 1u, TNW_INSTRUMENT_LWIR, 7u, &duplicate),
              TNW_ERR_BUSY);
    CHECK_U64(duplicate, 1u);
    CHECK_U64(tnw_payload_credits_used(&ctx), 1u);

    uint64_t desc2 = 0u;
    CHECK_U64(tnw_payload_submit(&ctx, 12u, true, 2u, TNW_INSTRUMENT_GNSS_R, 2u, &desc2),
              TNW_OK);
    CHECK_U64(desc2, 2u);
    CHECK_U64(tnw_payload_submit(&ctx, 13u, true, 3u, TNW_INSTRUMENT_VNIR, 3u, &desc),
              TNW_ERR_FULL);
    CHECK_U64(tnw_payload_complete(&ctx, 1u, 1u, 100u, false, 20u, 30u), TNW_ERR_CORRUPT);
    const tnw_payload_descriptor *d = tnw_payload_find(&ctx, 1u);
    CHECK(d != NULL);
    if (d) {
        CHECK_U64(d->state, TNW_DESC_QUARANTINED);
    }
    CHECK_U64(tnw_payload_credits_used(&ctx), 2u);
    CHECK_U64(tnw_payload_quarantine_count(&ctx), 1u);
    CHECK_U64(tnw_payload_downlink_done(&ctx, 1u), TNW_ERR_STATE);
    CHECK_U64(tnw_payload_purge(&ctx, 1u), TNW_OK);
    CHECK_U64(tnw_payload_credits_used(&ctx), 1u);
    CHECK_U64(tnw_payload_purge(&ctx, 1u), TNW_ERR_STALE);

    CHECK_U64(tnw_payload_complete(&ctx, 2u, 4u, 1500u, true, 20u, 30u), TNW_OK);
    d = tnw_payload_find(&ctx, 2u);
    CHECK(d != NULL);
    if (d) {
        CHECK_U64(d->state, TNW_DESC_READY);
        CHECK_U64(d->sequence, 4u);
        CHECK_U64(d->byte_count, 1500u);
        CHECK(d->crc_ok);
    }
    CHECK_U64(tnw_payload_downlink_done(&ctx, 2u), TNW_OK);
    CHECK_U64(tnw_payload_credits_used(&ctx), 0u);

    uint64_t a = 0u;
    uint64_t b = 0u;
    CHECK_U64(tnw_payload_submit(&ctx, 100u, true, 10u, TNW_INSTRUMENT_LWIR, 1u, &a), TNW_OK);
    CHECK_U64(tnw_payload_submit(&ctx, 150u, true, 11u, TNW_INSTRUMENT_GNSS_R, 1u, &b),
              TNW_OK);
    CHECK_U64(tnw_payload_expire(&ctx, 199u), TNW_OK);
    d = tnw_payload_find(&ctx, a);
    CHECK(d != NULL);
    if (d) {
        CHECK_U64(d->state, TNW_DESC_ACQUIRING);
    }
    CHECK_U64(tnw_payload_expire(&ctx, 200u), TNW_OK);
    d = tnw_payload_find(&ctx, a);
    CHECK(d != NULL);
    if (d) {
        CHECK_U64(d->state, TNW_DESC_QUARANTINED);
    }
    d = tnw_payload_find(&ctx, b);
    CHECK(d != NULL);
    if (d) {
        CHECK_U64(d->state, TNW_DESC_ACQUIRING);
    }
    CHECK_U64(tnw_payload_purge(&ctx, a), TNW_OK);
    /* GNSS-R last accepted sequence in this context was 4. */
    CHECK_U64(tnw_payload_complete(&ctx, b, 5u, 100u, true, 160u, 201u), TNW_OK);
    CHECK_U64(tnw_payload_downlink_done(&ctx, b), TNW_OK);
    CHECK_U64(tnw_payload_credits_used(&ctx), 0u);
    phase_end(before);
}

/* ---------------------------------------------------------------- phase 8 */
static void phase_comm(void) {
    uint32_t before = phase_begin("bounded frame codec and fail-closed command policy");
    tnw_frame frame = {.version = TNW_FRAME_VERSION,
                       .type = (uint8_t)TNW_FRAME_TELEMETRY,
                       .flags = UINT16_C(0xA55A),
                       .sequence = UINT32_C(0x12345678),
                       .payload_len = 16u};
    for (unsigned i = 0u; i < 16u; ++i) {
        frame.payload[i] = (uint8_t)(i * 7u + 3u);
    }
    uint8_t wire[TNW_FRAME_MAX_ENCODED];
    size_t length = 0u;
    CHECK_U64(tnw_frame_encode(&frame, wire, sizeof wire, &length), TNW_OK);
    CHECK_U64(length, TNW_FRAME_OVERHEAD + 16u);
    CHECK_U64(wire[0], 'T');
    CHECK_U64(wire[1], 'N');
    CHECK_U64(wire[2], 'W');
    CHECK_U64(wire[3], 'F');
    tnw_frame decoded = {0};
    CHECK_U64(tnw_frame_decode(wire, length, &decoded), TNW_OK);
    CHECK_U64(decoded.version, TNW_FRAME_VERSION);
    CHECK_U64(decoded.type, TNW_FRAME_TELEMETRY);
    CHECK_U64(decoded.flags, frame.flags);
    CHECK_U64(decoded.sequence, frame.sequence);
    CHECK_U64(decoded.payload_len, 16u);
    CHECK_U64(decoded.payload[15], frame.payload[15]);

    for (unsigned i = 0u; i < (unsigned)length; ++i) {
        uint8_t bad[TNW_FRAME_MAX_ENCODED];
        (void)memcpy(bad, wire, length);
        bad[i] = (uint8_t)(bad[i] ^ 0x01u);
        CHECK_U64(tnw_frame_decode(bad, length, &decoded), TNW_ERR_CORRUPT);
    }
    CHECK_U64(tnw_frame_decode(wire, length - 1u, &decoded), TNW_ERR_CORRUPT);
    tnw_frame bad_meta = frame;
    bad_meta.version = 2u;
    CHECK_U64(tnw_frame_encode(&bad_meta, wire, sizeof wire, &length), TNW_ERR_INVALID);
    CHECK_U64(tnw_frame_encode(&frame, wire, TNW_FRAME_OVERHEAD + 15u, &length), TNW_ERR_FULL);

    tnw_frame cmd = {.version = TNW_FRAME_VERSION,
                     .type = (uint8_t)TNW_FRAME_CMD,
                     .flags = 0u,
                     .sequence = 10u,
                     .payload_len = 3u,
                     .payload = {1u, 2u, 3u}};
    tnw_cmd_policy prod = {.allow_unauth_dev = false};
    tnw_rx_ctx rx;
    tnw_rx_reset(&rx);
    tnw_frame accepted;
    CHECK_U64(tnw_comm_accept_cmd(&rx, &prod, &cmd, false, &accepted), TNW_ERR_DENIED);
    CHECK(!rx.synced);
    CHECK_U64(rx.last_sequence, 0u);
    CHECK_U64(tnw_comm_accept_cmd(&rx, &prod, &cmd, true, &accepted), TNW_OK);
    CHECK(rx.synced);
    CHECK_U64(rx.last_sequence, 10u);
    CHECK_U64(accepted.payload[2], 3u);
    CHECK_U64(tnw_comm_accept_cmd(&rx, &prod, &cmd, true, &accepted), TNW_ERR_STALE);
    tnw_frame older = cmd;
    older.sequence = 9u;
    CHECK_U64(tnw_comm_accept_cmd(&rx, &prod, &older, true, &accepted), TNW_ERR_STALE);
    tnw_frame newer = cmd;
    newer.sequence = 12u;
    CHECK_U64(tnw_comm_accept_cmd(&rx, &prod, &newer, true, &accepted), TNW_OK);

    tnw_cmd_policy dev = {.allow_unauth_dev = true};
    tnw_rx_reset(&rx);
    CHECK_U64(tnw_comm_accept_cmd(&rx, &dev, &cmd, false, &accepted), TNW_OK);
    tnw_frame wrong_type = cmd;
    wrong_type.type = (uint8_t)TNW_FRAME_TELEMETRY;
    wrong_type.sequence = 11u;
    CHECK_U64(tnw_comm_accept_cmd(&rx, &dev, &wrong_type, true, &accepted), TNW_ERR_INVALID);
    phase_end(before);
}

/* ---------------------------------------------------------------- phase 9 */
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
} sup_fixture;

static sup_fixture g_sf;

static void feed_sensors(sup_fixture *f, uint64_t now) {
    if (f->sensor_fed && now <= f->sensor_time) {
        return;
    }
    int32_t values[TNW_SENSOR_MAX_AXES] = {1, 2, 3};
    CHECK_U64(tnw_sensors_update(&f->sensors, TNW_SENSOR_RT_GYRO, now, values, true), TNW_OK);
    CHECK_U64(tnw_sensors_update(&f->sensors, TNW_SENSOR_MAG_PRIMARY, now, values, true),
              TNW_OK);
    f->sensor_fed = true;
    f->sensor_time = now;
}

static void fixture_init(sup_fixture *f, bool require_peer) {
    *f = (sup_fixture){0};
    CHECK_U64(tnw_sensors_init(&f->sensors, g_catalog), TNW_OK);
    f->eps_policy = test_eps_policy();
    CHECK_U64(tnw_eps_init(&f->eps, &f->eps_policy), TNW_OK);
    f->policy.require_peer_checkpoint_nominal = require_peer;
    f->policy.nominal_sensors.all_mask = UINT32_C(1) << TNW_SENSOR_RT_GYRO;
    f->policy.nominal_sensors.any_count = 1u;
    f->policy.nominal_sensors.any_mask[0] =
        (UINT32_C(1) << TNW_SENSOR_MAG_PRIMARY) | (UINT32_C(1) << TNW_SENSOR_MAG_BACKUP);
    CHECK_U64(tnw_supervisor_init(&f->sup, &f->policy), TNW_OK);
}

static void health_ok(sup_fixture *f, uint64_t now) {
    feed_sensors(f, now);
    f->health = (tnw_supervisor_health){0};
    f->health.fence_authority = true;
    f->health.sensors = &f->sensors;
    f->health.now = now;
    f->health.peer_checkpoint_valid = true;
    tnw_eps_sample s = test_eps_sample(now);
    CHECK_U64(tnw_eps_evaluate(&f->eps, &s, now, &f->health.eps), TNW_OK);
}

static void tick_sup(sup_fixture *f) {
    CHECK_U64(tnw_supervisor_tick(&f->sup, &f->health, &f->out), TNW_OK);
}

static void safe_to_nominal(sup_fixture *f) {
    CHECK_U64(tnw_supervisor_command(&f->sup, &f->health, TNW_MODE_NOMINAL, true), TNW_OK);
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_NOMINAL);
}

static void recover_from_emergency(sup_fixture *f, uint64_t now) {
    CHECK_U64(tnw_supervisor_command(&f->sup, &f->health, TNW_MODE_RECOVERY, true), TNW_OK);
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_RECOVERY);
    CHECK(f->out.hazardous_inhibit);
    CHECK(!f->out.payload_permit);
    CHECK(f->out.emergency_latched);
    CHECK_U64(tnw_supervisor_report_selftest(&f->sup, true), TNW_OK);
    health_ok(f, now);
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_SAFE);
    CHECK(!f->out.emergency_latched);
    CHECK(f->out.hazardous_inhibit);
    CHECK(!f->out.payload_permit);
}

static void phase_supervisor(void) {
    uint32_t before = phase_begin("supervisor mode, FDIR transitions and payload permit");
    make_catalog();
    sup_fixture *f = &g_sf;
    fixture_init(f, true);

    health_ok(f, 100u);
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_BOOT);
    CHECK_U64(f->out.load_mask, TNW_LOAD_HK);
    CHECK(f->out.hazardous_inhibit);
    CHECK(!f->out.payload_permit);
    CHECK((f->out.fault_flags & TNW_SUP_FAULT_SELFTEST) != 0u);
    CHECK_U64(tnw_supervisor_command(&f->sup, &f->health, TNW_MODE_NOMINAL, true),
              TNW_ERR_STATE);
    CHECK_U64(tnw_supervisor_report_selftest(&f->sup, true), TNW_OK);
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_SAFE);
    CHECK_U64(f->out.load_mask, TNW_LOAD_HK);
    CHECK_U64(f->out.fault_flags, 0u);
    CHECK(!f->out.payload_permit);
    CHECK(f->out.sensor_gate_ok);
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_SAFE);
    CHECK_U64(tnw_supervisor_command(&f->sup, &f->health, TNW_MODE_NOMINAL, false),
              TNW_ERR_DENIED);
    safe_to_nominal(f);
    CHECK_U64(f->out.load_mask, TNW_LOAD_ALL);
    CHECK(f->out.payload_permit);
    CHECK(!f->out.hazardous_inhibit);
    CHECK_U64(f->out.fault_flags, 0u);

    /* Sensor fault downgrade and fresh-command recovery. */
    health_ok(f, 110u);
    int32_t zeros[TNW_SENSOR_MAX_AXES] = {0, 0, 0};
    CHECK_U64(tnw_sensors_update(&f->sensors, TNW_SENSOR_RT_GYRO, 111u, zeros, false), TNW_OK);
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_SAFE);
    CHECK(!f->out.payload_permit);
    CHECK_U64(f->out.load_mask, TNW_LOAD_HK);
    CHECK((f->out.fault_flags & TNW_SUP_FAULT_SENSOR) != 0u);
    CHECK(!f->out.sensor_gate_ok);
    CHECK_U64(tnw_supervisor_command(&f->sup, &f->health, TNW_MODE_NOMINAL, true),
              TNW_ERR_DENIED);
    health_ok(f, 120u);
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_SAFE);
    safe_to_nominal(f);

    /* EPS low-power downgrade; no automatic upgrade. */
    health_ok(f, 130u);
    tnw_eps_sample low = test_eps_sample(130u);
    low.battery_mv = 9500;
    CHECK_U64(tnw_eps_evaluate(&f->eps, &low, 130u, &f->health.eps), TNW_OK);
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_LOW_POWER);
    CHECK_U64(f->out.load_mask, f->eps_policy.low_power_mask);
    CHECK(!f->out.payload_permit);
    CHECK(f->out.hazardous_inhibit);
    CHECK((f->out.fault_flags & TNW_SUP_FAULT_EPS) != 0u);
    health_ok(f, 140u);
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_LOW_POWER);
    safe_to_nominal(f);

    /* EPS emergency latches; recovery requires command, fresh selftest and
     * healthy inputs, then lands in SAFE. */
    health_ok(f, 150u);
    tnw_eps_sample critical = test_eps_sample(150u);
    critical.battery_mv = 8500;
    CHECK_U64(tnw_eps_evaluate(&f->eps, &critical, 150u, &f->health.eps), TNW_OK);
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_EMERGENCY);
    CHECK(f->out.emergency_latched);
    CHECK_U64(f->out.load_mask, f->eps_policy.emergency_mask);
    CHECK(!f->out.payload_permit);
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_EMERGENCY);
    CHECK_U64(tnw_supervisor_command(&f->sup, &f->health, TNW_MODE_SAFE, true),
              TNW_ERR_STATE);
    CHECK_U64(tnw_supervisor_command(&f->sup, &f->health, TNW_MODE_RECOVERY, false),
              TNW_ERR_DENIED);
    recover_from_emergency(f, 160u);
    safe_to_nominal(f);

    /* Fence fault enters emergency with all load candidates removed. */
    health_ok(f, 170u);
    f->health.fence_authority = false;
    f->health.fence_faults = TNW_FENCE_FAULT_AMBIGUOUS;
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_EMERGENCY);
    CHECK_U64(f->out.load_mask, 0u);
    CHECK(!f->out.payload_permit);
    CHECK((f->out.fault_flags & TNW_SUP_FAULT_FENCE) != 0u);
    recover_from_emergency(f, 180u);
    safe_to_nominal(f);

    /* Authority loss without latched fault drops to SAFE. */
    health_ok(f, 190u);
    f->health.fence_authority = false;
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_SAFE);
    CHECK_U64(f->out.load_mask, 0u);
    CHECK(!f->out.payload_permit);
    CHECK((f->out.fault_flags & TNW_SUP_FAULT_FENCE) != 0u);
    health_ok(f, 200u);
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_SAFE);
    CHECK_U64(f->out.load_mask, TNW_LOAD_HK);
    safe_to_nominal(f);

    /* Missing peer checkpoint blocks nominal when required by policy. */
    health_ok(f, 210u);
    f->health.peer_checkpoint_valid = false;
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_SAFE);
    CHECK(!f->out.payload_permit);
    CHECK((f->out.fault_flags & TNW_SUP_FAULT_PEER) != 0u);
    CHECK_U64(tnw_supervisor_command(&f->sup, &f->health, TNW_MODE_NOMINAL, true),
              TNW_ERR_DENIED);
    health_ok(f, 220u);
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_SAFE);
    safe_to_nominal(f);

    /* Stale EPS telemetry produces zero load candidates and fails to SAFE. */
    health_ok(f, 230u);
    tnw_eps_sample stale = test_eps_sample(100u);
    CHECK_U64(tnw_eps_evaluate(&f->eps, &stale, 230u, &f->health.eps), TNW_OK);
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_SAFE);
    CHECK_U64(f->out.load_mask, 0u);
    CHECK(!f->out.payload_permit);
    CHECK((f->out.fault_flags & TNW_SUP_FAULT_EPS) != 0u);
    health_ok(f, 240u);
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_SAFE);
    safe_to_nominal(f);

    /* A self-test failure from nominal latches emergency immediately. */
    CHECK_U64(tnw_supervisor_report_selftest(&f->sup, false), TNW_OK);
    tick_sup(f);
    CHECK_U64(f->out.mode, TNW_MODE_EMERGENCY);
    CHECK(f->out.emergency_latched);
    CHECK_U64(f->out.load_mask, f->eps_policy.emergency_mask);
    CHECK((f->out.fault_flags & TNW_SUP_FAULT_SELFTEST) != 0u);
    CHECK((f->out.fault_flags & TNW_SUP_FAULT_EMERGENCY_LATCHED) != 0u);
    phase_end(before);
}

/* --------------------------------------------------------------- phase 10 */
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
} mission_state;

static mission_state g_mission;

static bool mission_update_health_link(uint64_t now) {
    int32_t values[TNW_SENSOR_MAX_AXES] = {0, 0, 0};
    if (tnw_sensors_update(&g_mission.sensors, TNW_SENSOR_RT_GYRO, now, values, true) != TNW_OK ||
        tnw_sensors_update(&g_mission.sensors, TNW_SENSOR_MAG_PRIMARY, now, values, true) !=
            TNW_OK) {
        return false;
    }
    tnw_eps_sample sample = test_eps_sample(now);
    tnw_eps_outputs eps_out = {0};
    if (tnw_eps_evaluate(&g_mission.eps, &sample, now, &eps_out) != TNW_OK) {
        return false;
    }
    g_mission.health.now = now;
    g_mission.health.eps = eps_out;
    g_mission.health.fence_authority = tnw_fence_authority(&g_mission.fence);
    g_mission.health.fence_faults = tnw_fence_faults(&g_mission.fence);
    g_mission.health.sensors = &g_mission.sensors;
    g_mission.health.peer_checkpoint_valid = tnw_fence_peer_valid(&g_mission.fence);
    return true;
}

static void mission_task(void *arg) {
    (void)arg;
    rf_id timer = 0;
    if (rf_timer(rf_self(), 1u, 2u, 2u, &timer) != RF_OK) {
        g_mission.failed = true;
        return;
    }
    for (unsigned step = 1u; step <= 6u; ++step) {
        uint32_t bits = 0u;
        if (rf_wait(1u, true, 50u, &bits) != RF_OK || bits != 1u) {
            g_mission.failed = true;
            break;
        }
        if (rf_beat() != RF_OK) {
            g_mission.failed = true;
            break;
        }
        uint64_t now = rf_metrics().now;
        if (!mission_update_health_link(now)) {
            g_mission.failed = true;
            break;
        }
        if (step == 4u) {
            tnw_eps_sample low = test_eps_sample(now);
            low.battery_mv = 9500;
            if (tnw_eps_evaluate(&g_mission.eps, &low, now, &g_mission.health.eps) != TNW_OK) {
                g_mission.failed = true;
                break;
            }
        }
        tnw_supervisor_outputs out = {0};
        if (tnw_supervisor_tick(&g_mission.sup, &g_mission.health, &out) != TNW_OK) {
            g_mission.failed = true;
            break;
        }
        if (step == 1u) {
            if (out.mode != TNW_MODE_NOMINAL || !out.payload_permit ||
                tnw_payload_submit(&g_mission.payload, now, out.payload_permit, 1u,
                                   TNW_INSTRUMENT_LWIR, 1u, &g_mission.payload_desc) != TNW_OK) {
                g_mission.failed = true;
                break;
            }
        } else if (step == 2u) {
            if (out.mode != TNW_MODE_NOMINAL ||
                tnw_payload_complete(&g_mission.payload, g_mission.payload_desc, 1u, 500u, true,
                                     now, now) != TNW_OK) {
                g_mission.failed = true;
                break;
            }
        } else if (step == 3u) {
            if (out.mode != TNW_MODE_NOMINAL ||
                tnw_payload_downlink_done(&g_mission.payload, g_mission.payload_desc) != TNW_OK ||
                tnw_payload_credits_used(&g_mission.payload) != 0u) {
                g_mission.failed = true;
                break;
            }
            g_mission.payload_roundtrip = true;
        } else if (step == 4u) {
            if (out.mode != TNW_MODE_LOW_POWER || out.payload_permit) {
                g_mission.failed = true;
                break;
            }
            g_mission.saw_low_power = true;
        } else if (step == 5u) {
            if (out.mode != TNW_MODE_LOW_POWER) {
                g_mission.failed = true;
                break;
            }
            if (tnw_supervisor_command(&g_mission.sup, &g_mission.health, TNW_MODE_NOMINAL,
                                       true) != TNW_OK) {
                g_mission.failed = true;
                break;
            }
            if (tnw_supervisor_tick(&g_mission.sup, &g_mission.health, &out) != TNW_OK ||
                out.mode != TNW_MODE_NOMINAL || !out.payload_permit) {
                g_mission.failed = true;
                break;
            }
            g_mission.recovered_nominal = true;
        } else {
            if (out.mode != TNW_MODE_NOMINAL || !out.payload_permit) {
                g_mission.failed = true;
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
            size_t wire_len = 0u;
            tnw_frame decoded;
            if (tnw_frame_encode(&frame, wire, sizeof wire, &wire_len) != TNW_OK ||
                tnw_frame_decode(wire, wire_len, &decoded) != TNW_OK ||
                decoded.sequence != (uint32_t)step || decoded.payload[0] != (uint8_t)out.mode) {
                g_mission.failed = true;
                break;
            }
            g_mission.telemetry_frames++;
        }
        g_mission.steps++;
    }
    (void)rf_cancel(timer);
    (void)rf_beat();
}

static void phase_integration(void) {
    uint32_t before = phase_begin("R-FOS mission integration: fence/EPS/sensors/payload/comm");
    make_catalog();
    g_mission = (mission_state){0};
    CHECK_U64(tnw_sensors_init(&g_mission.sensors, g_catalog), TNW_OK);
    g_mission.eps_policy = test_eps_policy();
    CHECK_U64(tnw_eps_init(&g_mission.eps, &g_mission.eps_policy), TNW_OK);
    g_mission.payload_policy = (tnw_payload_policy){
        .max_credits = 2u,
        .max_outstanding = 1u,
        .max_product_bytes = {1000u, 2000u, 4000u},
        .acquisition_timeout = 20u,
    };
    CHECK_U64(tnw_payload_init(&g_mission.payload, &g_mission.payload_policy), TNW_OK);
    CHECK_U64(tnw_fence_init(&g_mission.fence, TNW_OBC_A), TNW_OK);
    tnw_arbiter_sample grant = {.self_enable = true, .readback_ok = true, .epoch = 7u};
    CHECK_U64(tnw_fence_update(&g_mission.fence, &grant), TNW_OK);
    CHECK(tnw_fence_authority(&g_mission.fence));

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
    for (unsigned i = 0u; i < TNW_FW_DIGEST_BYTES; ++i) {
        peer.config_digest[i] = (uint8_t)(0x40u + i);
        cp.config_digest[i] = peer.config_digest[i];
    }
    CHECK_U64(tnw_fence_accept_peer(&g_mission.fence, &cp, &peer), TNW_OK);
    CHECK(tnw_fence_peer_valid(&g_mission.fence));

    g_mission.sup_policy.require_peer_checkpoint_nominal = true;
    g_mission.sup_policy.nominal_sensors.all_mask = UINT32_C(1) << TNW_SENSOR_RT_GYRO;
    g_mission.sup_policy.nominal_sensors.any_count = 1u;
    g_mission.sup_policy.nominal_sensors.any_mask[0] =
        (UINT32_C(1) << TNW_SENSOR_MAG_PRIMARY) | (UINT32_C(1) << TNW_SENSOR_MAG_BACKUP);
    CHECK_U64(tnw_supervisor_init(&g_mission.sup, &g_mission.sup_policy), TNW_OK);
    CHECK_U64(tnw_supervisor_report_selftest(&g_mission.sup, true), TNW_OK);
    CHECK(mission_update_health_link(0u));
    tnw_supervisor_outputs out = {0};
    CHECK_U64(tnw_supervisor_tick(&g_mission.sup, &g_mission.health, &out), TNW_OK);
    CHECK_U64(out.mode, TNW_MODE_SAFE);
    CHECK_U64(tnw_supervisor_command(&g_mission.sup, &g_mission.health, TNW_MODE_NOMINAL, true),
              TNW_OK);
    CHECK_U64(tnw_supervisor_tick(&g_mission.sup, &g_mission.health, &out), TNW_OK);
    CHECK_U64(out.mode, TNW_MODE_NOMINAL);
    CHECK(out.payload_permit);

    CHECK_U64(rf_init(), RF_OK);
    rf_id task = 0;
    CHECK_U64(rf_create(1u, mission_task, NULL, &task), RF_OK);
    CHECK_U64(rf_monitor(task, 0u, 5u), RF_OK);
    unsigned guard = 0u;
    bool tripped = false;
    bool time_failed = false;
    while (!g_mission.failed && g_mission.steps < 6u && guard < 100u) {
        guard++;
        rf_status run = rf_run(32u);
        if (run == RF_TRIP) {
            tripped = true;
            break;
        }
        if (g_mission.steps >= 6u) {
            break;
        }
        if (!advance_kernel_one()) {
            time_failed = true;
            break;
        }
    }
    CHECK(!tripped);
    CHECK(!time_failed);
    CHECK(!g_mission.failed);
    CHECK(guard < 100u);
    CHECK_U64(g_mission.steps, 6u);
    CHECK_U64(g_mission.telemetry_frames, 6u);
    CHECK(g_mission.saw_low_power);
    CHECK(g_mission.recovered_nominal);
    CHECK(g_mission.payload_roundtrip);
    rf_stats stats = rf_metrics();
    CHECK(!stats.inhibited);
    CHECK_U64(stats.now, 12u);
    CHECK(stats.switches >= 6u);
    rf_record record;
    CHECK_U64(rf_fault(0u, &record), RF_EMPTY);
    CHECK_U64(rf_shutdown(), RF_OK);
    phase_end(before);
}

bool sf2_selftest(void) {
    g_checks = 0u;
    g_failures = 0u;
    g_phase = 0u;

    phase_runtime();
    phase_systick();
    phase_kernel();
    phase_fence();
    phase_eps();
    phase_sensors();
    phase_payload();
    phase_comm();
    phase_supervisor();
    phase_integration();

    CHECK_U64(sf2_unexpected_irqs, 0u);
    CHECK(sf2_systick_irqs > 0u);

    bool ok = g_failures == 0u && sf2_unexpected_irqs == 0u;
    sf2_console_puts("summary: phases=");
    sf2_console_u32(g_phase);
    sf2_console_puts(" checks=");
    sf2_console_u32(g_checks);
    sf2_console_puts(" failures=");
    sf2_console_u32(g_failures);
    sf2_console_puts(" faults=0 unexpected_irqs=");
    sf2_console_u32(sf2_unexpected_irqs);
    sf2_console_puts(" systick_irq=yes\n");
    if (ok) {
        sf2_console_puts("BOOT SELFTEST PASS (TN-Watch-1 SF2/QEMU development scope only)\n");
    } else {
        sf2_console_puts("BOOT SELFTEST FAIL (TN-Watch-1 SF2/QEMU development scope only)\n");
    }
    return ok;
}
