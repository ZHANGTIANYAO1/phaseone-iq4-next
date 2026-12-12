#ifndef IQ4_IMAGE_WARP_H
#define IQ4_IMAGE_WARP_H
#include <stddef.h>
#include <stdint.h>
/* Destination-to-source homography, Q16.16 coefficients; packed u8 channels.
 * No ownership transfer, allocation, device I/O or RAW color conversion.
 * Source and destination are disjoint. Out-of-source pixels are black.
 * Four-channel layout is native A,R,G,B and border alpha is255.
 */
int iw_warp_u8(const uint8_t *source, size_t source_bytes, uint32_t width,
               uint32_t height, size_t source_stride, uint8_t *destination,
               size_t destination_bytes, size_t destination_stride,
               unsigned channels, const int32_t inverse_homography[9]);
#endif
