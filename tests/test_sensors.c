#include "tnw/tnw_sensors.h"
#include "test_util.h"

static void make_catalog(tnw_sensor_desc *catalog) {
    for (unsigned i = 0; i < TNW_SENSOR_COUNT; ++i) {
        catalog[i] = (tnw_sensor_desc){
            .axes = 3u, .min_value = -100000, .max_value = 100000, .max_age = 50u};
    }
    catalog[TNW_SENSOR_GNSS].axes = 1u;
    catalog[TNW_SENSOR_UV_DOSIMETER].axes = 1u;
    catalog[TNW_SENSOR_THERMAL].max_age = 100u;
}

static void sample3(tnw_sensors_ctx *ctx, tnw_sensor_id id, uint64_t t, bool valid) {
    int32_t values[TNW_SENSOR_MAX_AXES] = {1, -2, 3};
    TNW_CHECK_U64(tnw_sensors_update(ctx, id, t, values, valid), TNW_OK);
}

int main(void) {
    tnw_sensor_gate gate = {0};
    TNW_CHECK_U64(tnw_sensor_gate_validate(&gate), TNW_OK);
    gate.all_mask = (UINT32_C(1) << TNW_SENSOR_COUNT);
    TNW_CHECK_U64(tnw_sensor_gate_validate(&gate), TNW_ERR_RANGE);
    gate = (tnw_sensor_gate){0};
    gate.any_count = TNW_SUP_MAX_ANY_GATES + 1u;
    TNW_CHECK_U64(tnw_sensor_gate_validate(&gate), TNW_ERR_RANGE);
    gate = (tnw_sensor_gate){.any_count = 1u};
    gate.any_mask[0] = 0u;
    TNW_CHECK_U64(tnw_sensor_gate_validate(&gate), TNW_ERR_RANGE);
    gate.any_mask[0] = UINT32_C(1) << TNW_SENSOR_COUNT;
    TNW_CHECK_U64(tnw_sensor_gate_validate(&gate), TNW_ERR_RANGE);
    TNW_CHECK_U64(tnw_sensor_gate_validate(NULL), TNW_ERR_INVALID);

    tnw_sensor_desc catalog[TNW_SENSOR_COUNT];
    make_catalog(catalog);
    tnw_sensor_desc bad[TNW_SENSOR_COUNT];
    tnw_sensors_ctx ctx;
    TNW_CHECK_U64(tnw_sensors_init(NULL, catalog), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_sensors_init(&ctx, NULL), TNW_ERR_INVALID);
    for (unsigned i = 0; i < TNW_SENSOR_COUNT; ++i) {
        bad[i] = catalog[i];
    }
    bad[TNW_SENSOR_STAR_TRACKER].axes = 0u;
    TNW_CHECK_U64(tnw_sensors_init(&ctx, bad), TNW_ERR_RANGE);
    for (unsigned i = 0; i < TNW_SENSOR_COUNT; ++i) {
        bad[i] = catalog[i];
    }
    bad[TNW_SENSOR_MAG_PRIMARY].axes = 4u;
    TNW_CHECK_U64(tnw_sensors_init(&ctx, bad), TNW_ERR_RANGE);
    for (unsigned i = 0; i < TNW_SENSOR_COUNT; ++i) {
        bad[i] = catalog[i];
    }
    bad[TNW_SENSOR_BATTERY].min_value = bad[TNW_SENSOR_BATTERY].max_value;
    TNW_CHECK_U64(tnw_sensors_init(&ctx, bad), TNW_ERR_RANGE);
    for (unsigned i = 0; i < TNW_SENSOR_COUNT; ++i) {
        bad[i] = catalog[i];
    }
    bad[TNW_SENSOR_VNIR].max_age = 0u;
    TNW_CHECK_U64(tnw_sensors_init(&ctx, bad), TNW_ERR_RANGE);

    TNW_CHECK_U64(tnw_sensors_init(&ctx, catalog), TNW_OK);
    TNW_CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_STAR_TRACKER, 100u), TNW_SENSOR_UNKNOWN);
    TNW_CHECK_U64(tnw_sensors_healthy_mask(&ctx, 100u), 0u);
    gate = (tnw_sensor_gate){.all_mask = UINT32_C(1) << TNW_SENSOR_STAR_TRACKER};
    TNW_CHECK_U64(tnw_sensors_check(&ctx, 100u, &gate), TNW_ERR_DENIED);

    /* A valid 3-axis sample is OK through the exact max_age boundary. */
    sample3(&ctx, TNW_SENSOR_STAR_TRACKER, 100u, true);
    TNW_CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_STAR_TRACKER, 100u), TNW_SENSOR_OK);
    TNW_CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_STAR_TRACKER, 150u), TNW_SENSOR_OK);
    TNW_CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_STAR_TRACKER, 151u), TNW_SENSOR_STALE);
    TNW_CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_STAR_TRACKER, 99u), TNW_SENSOR_STALE);
    TNW_CHECK_U64(tnw_sensors_check(&ctx, 150u, &gate), TNW_OK);
    TNW_CHECK_U64(tnw_sensors_check(&ctx, 151u, &gate), TNW_ERR_DENIED);

    /* Non-increasing timestamps are rejected as stale without losing the last
     * valid sample. */
    int32_t values[TNW_SENSOR_MAX_AXES] = {4, 5, 6};
    TNW_CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_STAR_TRACKER, 100u, values, true),
                  TNW_ERR_STALE);
    TNW_CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_STAR_TRACKER, 99u, values, true),
                  TNW_ERR_STALE);
    TNW_CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_STAR_TRACKER, 120u), TNW_SENSOR_OK);

    /* Out-of-range active axis faults the channel and does not advance time. */
    values[2] = 100001;
    TNW_CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_STAR_TRACKER, 101u, values, true),
                  TNW_ERR_RANGE);
    TNW_CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_STAR_TRACKER, 101u), TNW_SENSOR_FAULT);
    TNW_CHECK_U64(tnw_sensors_healthy_mask(&ctx, 101u) &
                      (UINT32_C(1) << TNW_SENSOR_STAR_TRACKER),
                  0u);

    /* A fresh in-range sample recovers from a previous range fault. */
    values[2] = -100000;
    TNW_CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_STAR_TRACKER, 102u, values, true), TNW_OK);
    TNW_CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_STAR_TRACKER, 102u), TNW_SENSOR_OK);

    /* A single-axis channel ignores values beyond its active axis. */
    values[0] = -100000;
    values[1] = 100001;
    values[2] = 100001;
    TNW_CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_GNSS, 100u, values, true), TNW_OK);
    TNW_CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_GNSS, 100u), TNW_SENSOR_OK);

    /* valid=false faults; later fresh valid sample recovers. */
    sample3(&ctx, TNW_SENSOR_MAG_PRIMARY, 100u, true);
    sample3(&ctx, TNW_SENSOR_MAG_PRIMARY, 110u, false);
    TNW_CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_MAG_PRIMARY, 110u), TNW_SENSOR_FAULT);
    sample3(&ctx, TNW_SENSOR_MAG_PRIMARY, 120u, true);
    TNW_CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_MAG_PRIMARY, 120u), TNW_SENSOR_OK);

    /* Redundant magnetometer gate: primary fault is tolerated only while the
     * backup is healthy; both unavailable denies nominal health. */
    tnw_sensor_gate mag_gate = {0};
    mag_gate.any_count = 1u;
    mag_gate.any_mask[0] = (UINT32_C(1) << TNW_SENSOR_MAG_PRIMARY) |
                           (UINT32_C(1) << TNW_SENSOR_MAG_BACKUP);
    sample3(&ctx, TNW_SENSOR_MAG_BACKUP, 100u, true);
    TNW_CHECK_U64(tnw_sensors_check(&ctx, 120u, &mag_gate), TNW_OK);
    sample3(&ctx, TNW_SENSOR_MAG_PRIMARY, 130u, false);
    TNW_CHECK_U64(tnw_sensors_check(&ctx, 130u, &mag_gate), TNW_OK);
    sample3(&ctx, TNW_SENSOR_MAG_BACKUP, 140u, false);
    TNW_CHECK_U64(tnw_sensors_check(&ctx, 140u, &mag_gate), TNW_ERR_DENIED);
    sample3(&ctx, TNW_SENSOR_MAG_PRIMARY, 150u, true);
    TNW_CHECK_U64(tnw_sensors_check(&ctx, 150u, &mag_gate), TNW_OK);

    /* all_mask plus multiple any-of groups. */
    sample3(&ctx, TNW_SENSOR_RT_GYRO, 150u, true);
    tnw_sensor_gate combo = {.all_mask = UINT32_C(1) << TNW_SENSOR_RT_GYRO, .any_count = 2u};
    combo.any_mask[0] = mag_gate.any_mask[0];
    combo.any_mask[1] = (UINT32_C(1) << TNW_SENSOR_STAR_TRACKER) |
                        (UINT32_C(1) << TNW_SENSOR_FINE_SUN);
    TNW_CHECK_U64(tnw_sensors_check(&ctx, 150u, &combo), TNW_OK);
    /* Star tracker is stale at 153 (> max_age 50 from 102). */
    TNW_CHECK_U64(tnw_sensors_check(&ctx, 153u, &combo), TNW_ERR_DENIED);
    sample3(&ctx, TNW_SENSOR_FINE_SUN, 150u, true);
    TNW_CHECK_U64(tnw_sensors_check(&ctx, 153u, &combo), TNW_OK);

    /* Healthy mask only includes fresh OK channels. */
    uint32_t healthy = tnw_sensors_healthy_mask(&ctx, 153u);
    TNW_CHECK((healthy & (UINT32_C(1) << TNW_SENSOR_RT_GYRO)) != 0u);
    TNW_CHECK((healthy & (UINT32_C(1) << TNW_SENSOR_STAR_TRACKER)) == 0u);
    TNW_CHECK_U64(healthy & (UINT32_C(1) << TNW_SENSOR_COUNT), 0u);

    TNW_CHECK_U64(tnw_sensors_update(NULL, TNW_SENSOR_GNSS, 1u, values, true), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_COUNT, 1u, values, true), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_sensors_update(&ctx, TNW_SENSOR_GNSS, 200u, NULL, true), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_sensors_status(&ctx, TNW_SENSOR_COUNT, 150u), TNW_SENSOR_UNKNOWN);
    TNW_CHECK_U64(tnw_sensors_check(&ctx, 150u, NULL), TNW_ERR_INVALID);

    return tnw_test_summary("sensors");
}
