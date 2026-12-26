#ifndef TNW_SENSORS_H
#define TNW_SENSORS_H
#include "tnw/tnw_types.h"

/* Sensor-suite validation and staleness model (development scope).
 *
 * Logical channels correspond to the supplied TN-Watch-1 hardware list.  Range
 * and age limits are supplied in the caller-owned catalog; no value in this
 * header is a device datasheet limit.  This module performs range/timestamp
 * checks and health aggregation only.  It does not implement calibration,
 * sensor fusion, cross-axis plausibility, hardware bus access or FDIR voting. */

#define TNW_SENSOR_MAX_AXES 3u
#define TNW_SUP_MAX_ANY_GATES 8u

typedef enum {
    TNW_SENSOR_STAR_TRACKER = 0, /* CubeStar star tracker */
    TNW_SENSOR_FINE_SUN,         /* CubeSense fine sun sensor */
    TNW_SENSOR_EARTH_HORIZON,    /* CubeSense Earth horizon sensor */
    TNW_SENSOR_RT_GYRO,          /* radiation-tolerant 3-axis gyroscope */
    TNW_SENSOR_RT_ACCEL,         /* radiation-tolerant 3-axis accelerometer */
    TNW_SENSOR_MAG_PRIMARY,      /* space-grade 3-axis magnetometer */
    TNW_SENSOR_MAG_BACKUP,       /* redundant 3-axis magnetometer backup */
    TNW_SENSOR_GNSS,             /* space-qualified GNSS receiver */
    TNW_SENSOR_LWIR,             /* LWIR 8-12 um microbolometer */
    TNW_SENSOR_GNSS_R,           /* GNSS-R L1/L5 reflectometry receiver */
    TNW_SENSOR_VNIR,             /* compact VNIR hyperspectral spectrometer */
    TNW_SENSOR_UV_DOSIMETER,     /* SiC UV dosimeter */
    TNW_SENSOR_SOLAR_IRRADIANCE, /* calibrated photodiode solar irradiance */
    TNW_SENSOR_ATMOSPHERE,       /* radiation-tolerant photodiode atmospheric */
    TNW_SENSOR_MEMS_GYRO,        /* 3-axis MEMS gyroscope */
    TNW_SENSOR_MEMS_ACCEL,       /* 3-axis MEMS accelerometer */
    TNW_SENSOR_TID,              /* space-grade total-ionizing-dose monitor */
    TNW_SENSOR_THERMAL,          /* PT1000 / space-qualified thermistors */
    TNW_SENSOR_BATTERY,          /* battery voltage/current/temperature */
    TNW_SENSOR_POWER_TELEMETRY,  /* EPS power voltage/current telemetry */
    TNW_SENSOR_VIBRATION,        /* structural vibration/acceleration */
    TNW_SENSOR_PAYLOAD_FEEDBACK, /* payload positioning/attitude feedback */
    TNW_SENSOR_COUNT             /* 22 logical channels; not a valid channel id */
} tnw_sensor_id;

typedef struct {
    uint8_t axes; /* 1..3 active axes */
    int32_t min_value;
    int32_t max_value;
    uint64_t max_age;
} tnw_sensor_desc;

typedef struct {
    tnw_sensor_desc desc[TNW_SENSOR_COUNT];
    uint64_t sample_time[TNW_SENSOR_COUNT];
    int32_t value[TNW_SENSOR_COUNT][TNW_SENSOR_MAX_AXES];
    bool sampled[TNW_SENSOR_COUNT];
    bool fault[TNW_SENSOR_COUNT];
    bool initialized;
} tnw_sensors_ctx;

typedef enum {
    TNW_SENSOR_UNKNOWN = 0,
    TNW_SENSOR_OK,
    TNW_SENSOR_STALE,
    TNW_SENSOR_FAULT
} tnw_sensor_state;

typedef struct {
    uint32_t all_mask;                    /* every listed channel must be OK */
    uint32_t any_mask[TNW_SUP_MAX_ANY_GATES]; /* each group needs >= 1 OK channel */
    uint8_t any_count;
} tnw_sensor_gate;

tnw_status tnw_sensor_gate_validate(const tnw_sensor_gate *gate);
tnw_status tnw_sensors_init(tnw_sensors_ctx *ctx, const tnw_sensor_desc *catalog);
tnw_status tnw_sensors_update(tnw_sensors_ctx *ctx, tnw_sensor_id id, uint64_t sample_time,
                              const int32_t values[TNW_SENSOR_MAX_AXES], bool valid);
tnw_sensor_state tnw_sensors_status(const tnw_sensors_ctx *ctx, tnw_sensor_id id, tnw_time_t now);
uint32_t tnw_sensors_healthy_mask(const tnw_sensors_ctx *ctx, tnw_time_t now);
tnw_status tnw_sensors_check(const tnw_sensors_ctx *ctx, tnw_time_t now,
                             const tnw_sensor_gate *gate);

#endif
