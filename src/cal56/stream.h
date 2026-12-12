#ifndef STREAM56_H
#define STREAM56_H
#include <stdint.h>
#include <stddef.h>
typedef struct {uint64_t lo; int64_t hi;} i128_56;
typedef struct {
    int64_t rows,cols,a,b,clip_a,clip_b,square;
    i128_56 total,row,col,residual,xlag,ylag;
} phase56;
typedef struct {
    const uint16_t *pixels; /* first requested sample, not the row origin */
    size_t samples;
    uint32_t stride,x,y,w,h;
} strip56;
/* Fill two independent strip descriptors. Both must begin at (x,y) and
   contain w columns and the same number of rows in [1,remaining].
   Their storage need only remain valid until the next callback or return.
   Return 0 on success; nonzero aborts with no result publication. */
typedef int (*source56)(void *,uint32_t x,uint32_t y,uint32_t w,
                        uint32_t remaining,strip56 pair[2]);
enum { P56_INVALID=-1, P56_READ=-2, P56_STRIP=-3 };
/* Synchronous. CFA16LE inputs, independent pitches in samples, original
   absolute parity EE EO OE OO. Supply 4*w int32 scratch entries.
   Do not alias writable regions to inputs or mutate during consumption.
   Scratch is unspecified after return. Any error leaves results unchanged.
   Success means complete arithmetic only; clipped pairs are still counted. */
int pair56(source56 read_pair,void *context,uint32_t width,uint32_t height,
    uint32_t x,uint32_t y,uint32_t w,uint32_t h,const uint16_t clip[4],
    uint32_t neon,int32_t *scratch,size_t count,phase56 *result,size_t slots);
#endif
