#ifndef HIGHLIGHT54_H
#define HIGHLIGHT54_H
#include <stddef.h>
#include <stdint.h>
typedef struct {
    uint64_t n, below_black, equal_black, below_or_equal_one, exact_low_boundary;
    uint64_t above_or_equal_99, at_or_above_white, exactly_white, above_white, full_code;
    uint64_t isolated99, supported99, high_with_half_neighbor, white_with_white_neighbor;
    uint64_t maximum, adjacent_pair_peak, block_2x2_peak;
} h54_result;
/* Length and stride in uint16_t elements. Output order EE, EO, OE, OO.
 * For valid dimensions all three buffers must be distinct. Keep the source
 * stable until return. No writes on rejection. simd: 0 scalar, 1 AArch64 NEON. */
size_t h54_words(uint32_t width);
int h54_scan(const uint16_t *src,size_t words,uint32_t stride,uint32_t width,uint32_t height,
             uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint32_t black,uint32_t white,
             unsigned simd,uint16_t *scratch,size_t capacity,h54_result *out,size_t slots);
#endif
