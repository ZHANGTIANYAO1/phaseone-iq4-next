#ifndef IQ4_CODEC8_ENCODE_H
#define IQ4_CODEC8_ENCODE_H

#include <stddef.h>
#include <stdint.h>

/* Bounds include the original LE 32-bit row-size footer. Supported sensor
 * lines contain at least one full group of eight u16 mosaic values. */
size_t iq4_codec8_row_capacity(uint32_t width);

/* Encode one RAW row with independent even/odd predictors. Source and
 * destination must not overlap. Returns encoded size, or zero on rejection.
 * The destination must supply the capacity above even for highly compressible
 * input. The routine leaves destination bytes beyond the result untouched. */
size_t iq4_codec8_encode_row(const uint16_t *source, uint32_t width,
                            unsigned char *destination, size_t capacity);

#endif
