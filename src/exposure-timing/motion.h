#ifndef IQ4_RC64_MOTION_H
#define IQ4_RC64_MOTION_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { RC64_BACK=1, RC64_XF=2, RC64_CAMERA_X_RIGHT_Y_DOWN_Z_FORWARD=1 };
enum rc64_time_kind {
    RC64_UNKNOWN, RC64_SENSOR_SAMPLE, RC64_ROW_OPTICAL,
    RC64_AP_BATCH, RC64_SOFTWARE_IRQ, RC64_EXIF, RC64_FPGA_DURATION
};
enum rc64_result {
    RC64_OK, RC64_INVALID, RC64_DOMAIN, RC64_SAMPLE_TIME, RC64_WINDOW_TIME,
    RC64_CALIBRATION, RC64_COVERAGE, RC64_GAP, RC64_RANGE, RC64_UNCERTAIN
};
enum { RC64_RING=256, RC64_KNOTS=16 };

/* One owner per source and session. Caller supplies the unwrapped hardware
 * counter and sequence plus the mapped monotonic ns timestamp. A batch time
 * is never promoted to a sample. Reset on a clock or calibration change.
 * Timestamp errors are absolute bounds. UINT32_MAX denotes unknown and
 * zero is reserved for an explicitly established exact time. */
struct rc64_sample {
    uint64_t session, sequence, raw_tick, at_ns;
    uint32_t source, kind, clock_id, calibration_id, at_err_ns;
    int32_t counts[3];
};
struct rc64_motion {
    uint64_t session;
    uint32_t source, head, count;
    struct rc64_sample ring[RC64_RING];
};

struct rc64_light { uint64_t at_ns; double level; };
/* Calibrated normal-capture row gate intersected with measured LS light.
 * Use a separate window per row/field when its throughput or timing differs.
 * light_err_ns bounds the common time offset of the calibrated light curve. */
struct rc64_window {
    uint64_t session, capture_id, begin_ns, end_ns;
    uint32_t source, kind, clock_id, calibration_id;
    uint32_t begin_err_ns, end_err_ns, light_err_ns, knots;
    struct rc64_light light[RC64_KNOTS];
};
/* Measured calibration with external evidence for this source, time mapping,
 * lens mode and session. All bounds must be supplied, no device defaults.
 * rate_error_rad_s bounds rate measurement, bias and alignment residuals.
 * max_accel_rad_s2 bounds unresolved angular acceleration between samples. */
struct rc64_calibration {
    uint64_t session, valid_from_ns, valid_to_ns;
    uint32_t source, clock_id, calibration_id, verified;
    uint32_t max_gap_ns, max_err_ns, count_limit;
    double scale_rad_s[3], bias_rad_s[3], camera_from_imu[9];
    double rate_error_rad_s, max_accel_rad_s2, max_error_rad;
};
/* Requires robust brackets plus two samples guaranteed inside the light gate
 * (boundaries included). Prediction only. Small right-handed rotations from
 * the start of the effective window. Light-weighted central covariance, row-major.
 * No conversion to an image transform, focus or shutter command. */
struct rc64_prediction {
    double mean_rad[3], cov_rad2[9], error_rad, light_s;
    uint64_t session, capture_id, begin_ns, end_ns;
    uint64_t coverage_begin_ns, coverage_end_ns;
    uint32_t frame, source, clock_id, calibration_id, samples;
};

int rc64_motion_init(struct rc64_motion *, uint32_t source, uint64_t session);
int rc64_motion_push(struct rc64_motion *, const struct rc64_sample *);
int rc64_motion_predict(const struct rc64_motion *, const struct rc64_window *,
                        const struct rc64_calibration *, struct rc64_prediction *);

#ifdef __cplusplus
}
#endif
#endif
