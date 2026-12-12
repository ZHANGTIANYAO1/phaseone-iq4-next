#ifndef IQ4U_DETAIL_H
#define IQ4U_DETAIL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int iq4u_denoise(const uint16_t *source, uint16_t *output, float black,
                  float read_var, float shot, unsigned white);

#ifdef __cplusplus
}
#endif
#endif
