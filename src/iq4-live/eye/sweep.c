#include "sweep.h"
#include "score.h"

int iq4u_sweep_cancel(struct iq4u_sweep *run) {
    if (run) {
        run->state = IQ4U_FALLBACK;
        run->peak_index = -1;
        run->peak_step = 0;
        run->series = 0;
    }
    return IQ4U_FALLBACK;
}

int iq4u_sweep_begin(struct iq4u_sweep *run, uint64_t series, unsigned side,
                     unsigned radius, unsigned count, int direction, uint64_t max_age_us) {
    if (!run || !series || (side != IQ4U_EYE_LEFT && side != IQ4U_EYE_RIGHT) ||
        radius < 6 || radius > 48 || count < 3 || count > 15 ||
        (direction != 1 && direction != -1) || !max_age_us)
        return iq4u_sweep_cancel(run);
    run->series = series;
    run->side = side;
    run->radius = radius;
    run->count = count;
    run->direction = direction;
    run->max_age_us = max_age_us;
    run->used = 0;
    run->last_us = 0;
    run->floor_frame = 0;
    run->peak_index = -1;
    run->peak_step = 0;
    run->state = IQ4U_WAIT_SETTLE;
    return run->state;
}

int iq4u_sweep_settled(struct iq4u_sweep *run, uint64_t series, int32_t step,
                       uint64_t settled_us, uint64_t floor_frame) {
    if (!run || !series || run->series != series || settled_us <= run->last_us ||
        floor_frame < run->floor_frame || floor_frame == UINT64_MAX ||
        run->count < 3 || run->count > 15 || run->used > run->count)
        return iq4u_sweep_cancel(run);
    if (run->state == IQ4U_CHECK_PEAK) {
        if (run->used != run->count || step != run->peak_step)
            return iq4u_sweep_cancel(run);
    } else if (run->state == IQ4U_WAIT_SETTLE && run->used < run->count) {
        if (run->used && (run->direction == 1 ? step <= run->current_step : step >= run->current_step))
            return iq4u_sweep_cancel(run);
    } else return iq4u_sweep_cancel(run);
    run->floor_frame = floor_frame;
    run->settled_us = settled_us;
    run->current_step = step;
    run->state = IQ4U_WAIT_SAMPLE;
    return run->state;
}

int iq4u_sweep_push(struct iq4u_sweep *run, const struct iq4u_eye_sample *sample,
                    uint64_t now_us) {
    if (!run || !sample || run->state != IQ4U_WAIT_SAMPLE || !run->series ||
        run->series != sample->series || run->side != sample->side || run->radius != sample->radius ||
        run->current_step != sample->step || run->floor_frame == UINT64_MAX ||
        sample->frame != run->floor_frame+1 || sample->captured_us <= run->settled_us ||
        sample->captured_us > now_us || now_us-run->settled_us > run->max_age_us ||
        run->count < 3 || run->count > 15 || run->used > run->count ||
        !(sample->x >= run->radius && sample->x < 4096 && sample->y >= run->radius && sample->y < 4096 &&
          sample->mean > 0 && sample->mean <= 255 && sample->score >= 2 && sample->score <= 32513))
        return iq4u_sweep_cancel(run);
    if (!run->used) {
        run->anchor_x = sample->x;
        run->anchor_y = sample->y;
        run->level = sample->mean;
    }
    double horizontal = (double)sample->x - run->anchor_x;
    double vertical = (double)sample->y - run->anchor_y;
    if (25.*(horizontal*horizontal + vertical*vertical) > 9.*run->radius*run->radius ||
        100.*sample->mean < 85.*run->level || 100.*sample->mean > 115.*run->level)
        return iq4u_sweep_cancel(run);
    run->floor_frame = sample->frame;
    run->last_us = now_us;
    if (run->used == run->count) {
        if (run->peak_index < 1 || (unsigned)run->peak_index >= run->count-1 ||
            run->current_step != run->peak_step ||
            100.*sample->score < 95.*run->scores[run->peak_index] ||
            100.*sample->score > 125.*run->scores[run->peak_index]) return iq4u_sweep_cancel(run);
        run->state = IQ4U_CONFIRMED;
        return run->state;
    }
    run->scores[run->used] = sample->score;
    run->steps[run->used] = sample->step;
    ++run->used;
    if (run->used == run->count) {
        int peak = iq4u_eye_peak(run->scores, run->count);
        if (peak < 0) return iq4u_sweep_cancel(run);
        run->peak_index = peak;
        run->peak_step = run->steps[peak];
        run->state = IQ4U_CHECK_PEAK;
    } else run->state = IQ4U_WAIT_SETTLE;
    return run->state;
}
