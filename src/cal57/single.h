#ifndef SINGLE57_H
#define SINGLE57_H
#include <stddef.h>
#include <stdint.h>

/* One row-major band of native uint16 samples. Units are elements. */
typedef struct {
    const uint16_t *pixels;
    size_t samples;
    uint32_t stride, first_row, rows;
} band57;

/* Return zero and supply one or more complete rows starting at first_row.
   Data must remain stable until the next callback or return from single57. */
typedef int (*read57)(void *context, uint32_t first_row, uint32_t width,
                      uint32_t remaining, band57 *out);

typedef struct {
    uint64_t n, sum, zero, below_black, equal_black, below_or_equal_one;
    uint64_t exact_low_boundary, above_or_equal_99, at_or_above_white;
    uint64_t exactly_white, above_white, full_code, white_as_span, no_black;
    /* Nearest ranks. UINT64_MAX denotes an empty region. */
    uint64_t minimum, p001, p01, median, p99, p99999, maximum;
} stats57;

enum { S57_INPUT=-1, S57_ALLOC=-2, S57_READ=-3, S57_BAND=-4 };
/* Output slots 0..3 describe the active rectangle in absolute row/column
   parity order EE EO OE OO. Slots 4..7 cover the rest in the same order.
   Results are written only after success. The caller must provide stable,
   non-overlapping buffers and honest capacities. */
int single57(read57 read_band, void *context, uint32_t width, uint32_t height,
             uint32_t x, uint32_t y, uint32_t w, uint32_t h,
             uint32_t black, uint32_t white, stats57 *result, size_t slots);
#endif
