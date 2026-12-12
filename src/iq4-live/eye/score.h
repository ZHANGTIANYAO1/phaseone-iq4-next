#ifndef IQ4_UNIFIED_EYE_SCORE_H
#define IQ4_UNIFIED_EYE_SCORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int iq4u_eye_score(const uint8_t *gray, size_t bytes, unsigned width, unsigned height,
                   unsigned stride, unsigned x, unsigned y, unsigned radius, float *score);
int iq4u_eye_peak(const float *scores, unsigned count);

#ifdef __cplusplus
}
#endif
#endif
