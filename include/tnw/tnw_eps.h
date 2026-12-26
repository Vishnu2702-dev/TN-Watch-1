#ifndef TNW_EPS_H
#define TNW_EPS_H
#include "tnw/tnw_types.h"

/* EPS monitoring and load-permit policy model (development scope).
 *
 * Thresholds and load masks are supplied by the caller in tnw_eps_policy.
 * No value in this header is a KRYTEN-M3+/Dragonfly/EPS hardware limit.  The
 * model computes cautious software candidates only; independent EPS cutouts,
 * latching current limiters, battery protection and watchdog inhibit hardware
 * remain authoritative and are not implemented here. */

#define TNW_LOAD_HK (UINT32_C(1) << 0)
#define TNW_LOAD_COMMS (UINT32_C(1) << 1)
#define TNW_LOAD_ADCS (UINT32_C(1) << 2)
#define TNW_LOAD_THERMAL (UINT32_C(1) << 3)
#define TNW_LOAD_PAYLOAD (UINT32_C(1) << 4)
#define TNW_LOAD_ALL                                                                               \
    (TNW_LOAD_HK | TNW_LOAD_COMMS | TNW_LOAD_ADCS | TNW_LOAD_THERMAL | TNW_LOAD_PAYLOAD)

#define TNW_EPS_FAULT_STALE (UINT32_C(1) << 0)
#define TNW_EPS_FAULT_INVALID (UINT32_C(1) << 1)
#define TNW_EPS_FAULT_RANGE (UINT32_C(1) << 2)
#define TNW_EPS_FAULT_BATTERY_LOW (UINT32_C(1) << 3)
#define TNW_EPS_FAULT_BATTERY_CRITICAL (UINT32_C(1) << 4)
#define TNW_EPS_FAULT_TEMP_LOW (UINT32_C(1) << 5)
#define TNW_EPS_FAULT_TEMP_HIGH (UINT32_C(1) << 6)
#define TNW_EPS_FAULT_TEMP_CRITICAL (UINT32_C(1) << 7)
#define TNW_EPS_FAULT_SOC_LOW (UINT32_C(1) << 8)
#define TNW_EPS_FAULT_SOC_CRITICAL (UINT32_C(1) << 9)
#define TNW_EPS_FAULT_OVERCURRENT_DISCHARGE (UINT32_C(1) << 10)
#define TNW_EPS_FAULT_OVERCURRENT_CHARGE (UINT32_C(1) << 11)
#define TNW_EPS_FAULT_OVERVOLTAGE (UINT32_C(1) << 12)
#define TNW_EPS_FAULT_MPPT (UINT32_C(1) << 13)
#define TNW_EPS_FAULT_LCL (UINT32_C(1) << 14)
#define TNW_EPS_FAULT_EPS (UINT32_C(1) << 15)

typedef struct {
    uint64_t max_age;

    int32_t battery_critical_mv;
    int32_t battery_low_mv;
    int32_t battery_max_mv;

    int32_t battery_min_temp_mc;
    int32_t battery_low_temp_mc;
    int32_t battery_high_temp_mc;
    int32_t battery_crit_temp_mc;

    uint32_t battery_crit_soc_per_mille;
    uint32_t battery_low_soc_per_mille;

    int32_t max_charge_ma;
    int32_t max_discharge_ma;

    uint32_t nominal_mask;
    uint32_t low_power_mask;
    uint32_t safe_mask;
    uint32_t emergency_mask;
} tnw_eps_policy;

typedef struct {
    bool valid;                 /* EPS telemetry frame valid */
    uint64_t sample_time;       /* logical tick when measured */
    int32_t battery_mv;
    int32_t battery_current_ma; /* positive = charging, negative = discharging */
    int32_t battery_temp_mc;    /* milli-degrees Celsius */
    uint32_t battery_soc_per_mille;
    uint32_t mppt_valid_mask;   /* bit 0/1 per MPPT channel */
    int32_t mppt_mv[2];
    int32_t mppt_ma[2];
    uint32_t lcl_trip_mask;     /* hardware latch status bits per TNW_LOAD_* */
    uint32_t switch_feedback_mask;
    bool eps_fault;             /* EPS-reported fault / independent watchdog */
} tnw_eps_sample;

typedef enum {
    TNW_EPS_SAFE = 0,
    TNW_EPS_LOW_POWER,
    TNW_EPS_NOMINAL,
    TNW_EPS_EMERGENCY
} tnw_eps_state;

typedef struct {
    tnw_eps_state state;
    uint32_t active_faults;
    uint32_t latched_lcl_mask;
    uint32_t safe_mask;
    uint32_t low_power_mask;
    uint32_t nominal_mask;
    uint32_t emergency_mask;
    uint64_t solar_power_mw;
} tnw_eps_outputs;

typedef struct {
    bool initialized;
    tnw_eps_policy policy;
    uint32_t latched_lcl_mask;
} tnw_eps_ctx;

tnw_status tnw_eps_validate_policy(const tnw_eps_policy *policy);
tnw_status tnw_eps_init(tnw_eps_ctx *ctx, const tnw_eps_policy *policy);

/* Evaluate one telemetry sample.  Returns TNW_OK when evaluation completed
 * (including when faults are reported in outputs); TNW_ERR_INVALID/STATE for
 * bad arguments or uninitialised context.  Stale, invalid or out-of-range
 * telemetry is reported as TNW_EPS_SAFE with all candidate load masks zero. */
tnw_status tnw_eps_evaluate(tnw_eps_ctx *ctx, const tnw_eps_sample *sample, tnw_time_t now,
                            tnw_eps_outputs *out);

/* Clear selected latched LCL bits only after a fresh valid sample confirms
 * those channels are no longer reporting a trip.  The caller must also have
 * issued/verified the physical LCL reset path outside this model. */
tnw_status tnw_eps_reset_lcl(tnw_eps_ctx *ctx, uint32_t mask, const tnw_eps_sample *sample,
                             tnw_time_t now, tnw_eps_outputs *out);

#endif
