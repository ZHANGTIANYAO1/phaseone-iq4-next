#ifndef IQ4_UNIFIED_DETECTOR_H
#define IQ4_UNIFIED_DETECTOR_H
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    IQ4U_INPUT_BYTES = 320 * 320 * 3,
    IQ4U_OUTPUT_FLOATS = (40 * 40 + 20 * 20 + 10 * 10) * 16,
    IQ4U_SCRATCH_ALIGNMENT = 16
};

size_t iq4u_detect_bytes(void);
int iq4u_detect(const uint8_t *bgr320, void *scratch, size_t scratch_bytes, float *output);

#ifdef __cplusplus
}
#endif
#endif
