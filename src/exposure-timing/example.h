#ifndef IQ4_RC64_MOTION_EXAMPLE_H
#define IQ4_RC64_MOTION_EXAMPLE_H

/* Synthetic host fixture only. Never use these constants for a real sensor. */
#include "motion.h"

static inline int rc64_example(struct rc64_motion *m, struct rc64_window *w,
                               struct rc64_calibration *c) {
    const uint64_t a=1000000000, b=a+20000000;
    *w=(struct rc64_window){
        .session=1, .capture_id=7, .begin_ns=a, .end_ns=b,
        .source=RC64_BACK, .kind=RC64_ROW_OPTICAL, .clock_id=1, .calibration_id=1,
        .begin_err_ns=100, .end_err_ns=100, .light_err_ns=100, .knots=2,
        .light={{a,1},{b,1}}
    };
    *c=(struct rc64_calibration){
        .session=1, .valid_from_ns=a-500000000, .valid_to_ns=b+500000000,
        .source=RC64_BACK, .clock_id=1, .calibration_id=1, .verified=1,
        .max_gap_ns=1100000, .max_err_ns=1000, .count_limit=32768,
        .scale_rad_s={1e-5,1e-5,1e-5}, .camera_from_imu={1,0,0,0,1,0,0,0,1},
        .rate_error_rad_s=1e-6, .max_accel_rad_s2=0.01, .max_error_rad=1e-5
    };
    int rc=rc64_motion_init(m,c->source,c->session);
    for (unsigned i=0; !rc && i<23; ++i) {
        struct rc64_sample s={
            .session=1, .sequence=i+1, .raw_tick=5000+i, .at_ns=a-1000000+i*1000000,
            .source=RC64_BACK, .kind=RC64_SENSOR_SAMPLE, .clock_id=1, .calibration_id=1,
            .at_err_ns=100, .counts={0,1000,0}
        };
        rc=rc64_motion_push(m,&s);
    }
    return rc;
}
#endif
