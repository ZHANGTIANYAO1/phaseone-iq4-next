#ifndef IQ4_PREVIEW_BRIDGE_H
#define IQ4_PREVIEW_BRIDGE_H
#include <stddef.h>
#include <stdint.h>
/* Distinct contiguous 1024x764 RGB24 planes. dx,dy are externally
 * estimated source offsets. Zero on success. Errors leave dst untouched. */
int iq4_preview_rgb(const uint8_t *rgb, uint8_t *dst, int dx, int dy, size_t budget);
#endif
