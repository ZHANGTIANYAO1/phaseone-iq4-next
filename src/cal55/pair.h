#ifndef PAIR55_H
#define PAIR55_H
#include <stddef.h>
#include <stdint.h>
typedef struct { uint64_t lo; int64_t hi; } i128_55;
typedef struct {
    int64_t rows,cols,a,b,clip_a,clip_b,square;
    i128_55 total,row,col,residual,xlag,ylag;
} phase55;
/* Two immutable, distinct CFA16LE buffers of the same layout. Lengths in
   elements. clip[4] and result[4] in absolute EE,EO,OE,OO order.
   Nonoverlapping storage. Caller supplies 2*w int32 scratch elements.
   Returns -1 without writes on invalid geometry. Success is diagnostic
   only: even clipped or constant pairs have defined integer summaries. */
int pair55(const uint16_t *a,size_t na,const uint16_t *b,size_t nb,
    uint32_t stride,uint32_t width,uint32_t height,uint32_t x,uint32_t y,
    uint32_t w,uint32_t h,const uint16_t *clip,uint32_t neon,
    int32_t *scratch,size_t count,phase55 *result,size_t slots);
#endif
