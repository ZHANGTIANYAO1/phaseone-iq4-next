#ifndef IQ4U_PORTRAIT_H
#define IQ4U_PORTRAIT_H
#include "../eye/sweep.h"
#include <stddef.h>

/* Coordinates and left/right refer to the upright image, never the sitter. */
enum { IQ4U_EYE_OFF = 0, IQ4U_EYE_AUTO = 3 };
struct iq4u_target {
    float x[2], y[2], confidence;
    unsigned side, radius, width, height;
};
struct iq4u_frame {
    const uint8_t *bgr;
    size_t bytes;
    unsigned width, height, stride;
};

size_t iq4u_portrait_bytes(void);
/* -1 invalid, 0 off/no unique usable target, 1 target. (-1,-1) disables tap. */
int iq4u_locate(const struct iq4u_frame *frame, unsigned mode, int tx, int ty,
                void *workspace, size_t bytes, struct iq4u_target *target);
/* Explicit small-subject mode: one tapped 320px window, full-frame coordinates. */
int iq4u_locate_window(const struct iq4u_frame *frame, unsigned mode, int tx, int ty,
                       void *workspace, size_t bytes, struct iq4u_target *target);
/* Supply actual frame/series/step/time in sample. Failure invalidates score. */
int iq4u_measure(const struct iq4u_frame *frame, const struct iq4u_target *anchor,
                 const struct iq4u_target *current, struct iq4u_eye_sample *sample);
#endif
