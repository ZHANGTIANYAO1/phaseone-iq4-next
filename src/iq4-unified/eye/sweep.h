#ifndef IQ4_UNIFIED_EYE_SWEEP_H
#define IQ4_UNIFIED_EYE_SWEEP_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum iq4u_eye_side { IQ4U_EYE_LEFT = 1, IQ4U_EYE_RIGHT = 2 };
enum iq4u_sweep_status {
    IQ4U_FALLBACK = -1, IQ4U_WAIT_SETTLE = 1, IQ4U_WAIT_SAMPLE = 2,
    IQ4U_CHECK_PEAK = 3, IQ4U_CONFIRMED = 4
};

struct iq4u_eye_sample {
    uint64_t series, frame, captured_us;
    int32_t step;
    unsigned side, radius;
    float x, y, score, mean;
};

struct iq4u_sweep {
    uint64_t series, max_age_us, floor_frame, settled_us, last_us;
    unsigned side, radius, count, used;
    int direction, state, peak_index;
    int32_t current_step, peak_step, steps[15];
    float anchor_x, anchor_y, level, scores[15];
};

int iq4u_sweep_begin(struct iq4u_sweep *run, uint64_t series, unsigned side,
                     unsigned radius, unsigned count, int direction, uint64_t max_age_us);
int iq4u_sweep_settled(struct iq4u_sweep *run, uint64_t series, int32_t step,
                       uint64_t settled_us, uint64_t floor_frame);
int iq4u_sweep_push(struct iq4u_sweep *run, const struct iq4u_eye_sample *sample,
                    uint64_t now_us);
int iq4u_sweep_cancel(struct iq4u_sweep *run);

#ifdef __cplusplus
}
#endif
#endif
