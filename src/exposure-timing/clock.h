/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef IQ4_RC66_CLOCK_H
#define IQ4_RC66_CLOCK_H
#include "motion.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Set only from independently documented, per-conversion hardware evidence.
 * A sample counter inferred from FIFO order, a sampled FSYNC bit or a software
 * receipt (including an IRQ) is neither of these. */
enum rc66_origin { RC66_SENSOR_TICK=1, RC66_HARDWARE_LATCH=2 };
enum rc66_status { RC66_INTACT=1, RC66_LOST=2, RC66_SATURATED=4 };

/* One externally verified calibration segment, using expanded ticks.
 * tick_clock_id identifies the hardware source. clock_id is the destination
 * monotonic ns domain shared by the optical gate and rc64_calibration.
 * ns_num/tick_den includes measured frequency correction. drift_ppb bounds
 * the residual fractional rate error over [first_tick,last_tick]. */
struct rc66_clock {
    uint64_t session, first_tick, last_tick, anchor_tick, anchor_ns;
    uint32_t source, origin, tick_clock_id, clock_id, calibration_id, verified;
    uint32_t ns_num, tick_den, offset_err_ns, drift_ppb;
};

/* sequence and raw_tick are hardware-derived and unwrapped by the source.
 * sample_err_ns includes conversion/latching skew and tick quantization.
 * UINT32_MAX is unknown, zero requires independently proven exactness.
 * status must affirm continuity and absence of clipping. */
struct rc66_tick {
    uint64_t session, sequence, raw_tick;
    uint32_t source, origin, tick_clock_id, calibration_id;
    uint32_t kind, status, sample_err_ns;
    int32_t counts[3];
};

/* Single owner. Do not mix in direct rc64_motion_push calls. Start a fresh
 * segment on a gap, counter reset, calibration or source change. */
struct rc66_stream {
    struct rc66_clock map;
    struct rc64_calibration cal;
    struct rc64_motion motion;
};

/* Return enum rc64_result. Failed init invalidates the stream. Failed push
 * does not append. Successful pushes are available in stream.motion. */
int rc66_clock_init(struct rc66_stream *, const struct rc66_clock *,
                    const struct rc64_calibration *);
int rc66_clock_push(struct rc66_stream *, const struct rc66_tick *);

#ifdef __cplusplus
}
#endif
#endif
