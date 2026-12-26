#ifndef TNW_SUPERVISOR_H
#define TNW_SUPERVISOR_H
#include "tnw/tnw_eps.h"
#include "tnw/tnw_fence.h"
#include "tnw/tnw_sensors.h"
#include "tnw/tnw_types.h"

/* Mission supervisor mode FDIR model (development scope).
 *
 * Integrates fencing authority, EPS caution state, sensor health and peer
 * checkpoint freshness into a fail-safe mode machine.  Outputs are intents
 * only: the real spacecraft also requires independent hardware inhibits and
 * approved mode/parameter policy.  No actuator, heater, payload switch or bus
 * is driven by this module. */

typedef enum {
    TNW_MODE_BOOT = 0,
    TNW_MODE_SAFE,
    TNW_MODE_NOMINAL,
    TNW_MODE_LOW_POWER,
    TNW_MODE_EMERGENCY,
    TNW_MODE_RECOVERY
} tnw_mode;

#define TNW_SUP_FAULT_SELFTEST (UINT32_C(1) << 0)
#define TNW_SUP_FAULT_FENCE (UINT32_C(1) << 1)
#define TNW_SUP_FAULT_EPS (UINT32_C(1) << 2)
#define TNW_SUP_FAULT_SENSOR (UINT32_C(1) << 3)
#define TNW_SUP_FAULT_PEER (UINT32_C(1) << 4)
#define TNW_SUP_FAULT_EMERGENCY_LATCHED (UINT32_C(1) << 5)

typedef struct {
    tnw_sensor_gate nominal_sensors;
    bool require_peer_checkpoint_nominal;
} tnw_supervisor_policy;

typedef struct {
    bool fence_authority;
    uint32_t fence_faults;
    const tnw_sensors_ctx *sensors;
    tnw_time_t now;
    tnw_eps_outputs eps;
    bool peer_checkpoint_valid;
} tnw_supervisor_health;

typedef struct {
    tnw_mode mode;
    uint32_t load_mask;
    uint32_t fault_flags;
    bool payload_permit;
    bool hazardous_inhibit;
    bool sensor_gate_ok;
    bool emergency_latched;
} tnw_supervisor_outputs;

typedef struct {
    bool initialized;
    tnw_supervisor_policy policy;
    tnw_mode mode;
    bool selftest_passed;
    bool emergency_latched;
} tnw_supervisor_ctx;

tnw_status tnw_supervisor_policy_validate(const tnw_supervisor_policy *policy);
tnw_status tnw_supervisor_init(tnw_supervisor_ctx *ctx, const tnw_supervisor_policy *policy);

/* Report a self-test result.  Failure immediately enters latched EMERGENCY. */
tnw_status tnw_supervisor_report_selftest(tnw_supervisor_ctx *ctx, bool passed);

/* Evaluate safety and auto-downgrade transitions.  Never auto-upgrades to
 * NOMINAL; only an authorised command can release NOMINAL from SAFE/LOW_POWER. */
tnw_status tnw_supervisor_tick(tnw_supervisor_ctx *ctx, const tnw_supervisor_health *health,
                               tnw_supervisor_outputs *out);

/* Request a mode transition using an already-authorised command.
 * Supported targets: SAFE (from SAFE/NOMINAL/LOW_POWER), NOMINAL (from
 * SAFE/LOW_POWER with full health), RECOVERY (from EMERGENCY only, starts a
 * fresh self-test gate).  This function validates the caller's authorization
 * flag; it does not perform command authentication itself. */
tnw_status tnw_supervisor_command(tnw_supervisor_ctx *ctx, const tnw_supervisor_health *health,
                                  tnw_mode target, bool authorized);

#endif
