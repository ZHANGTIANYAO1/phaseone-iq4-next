/* Exact 1024x764 RGB -> 320x239 BGR followed by 81 black rows.
 * A horizontal cell is 16/5 source pixels. In units of 1/5 pixel,
 * its four weights are [5-i,5,5,1+i], i = destination column % 5.
 * A vertical cell has length 764 in units of 1/239 pixel. */
#include <string.h>

#if defined(IQ4LV_TEST) || defined(IQ4LV_VERTICAL_FIRST)
static inline uint8_t live_mean(uint32_t n) {
    const uint32_t d=16*764;
    const uint32_t q=n/d, rem=n-d*q;
    return (uint8_t)(q+(rem>d/2 || (rem==d/2 && (q&1))));
}
#endif

#ifdef IQ4LV_VERTICAL_FIRST
static inline void live_row(const struct iq4lv_frame *f,unsigned y,uint8_t *dst) {
    if (y>=239) {
        memset(dst,0,960);
        return;
    }
    unsigned start=y*764, top=start/239;
    const unsigned first=239-(start-top*239), rest=764-first-2*239;
    const unsigned fourth=rest<239?rest:239, last=rest-fourth;
    const uint8_t *a=f->rgb+(size_t)top*f->stride;
    const uint8_t *b=a+f->stride,*c=b+f->stride,*d=c+f->stride;
    const uint8_t *e=last?d+f->stride:d;
    for (unsigned group=0;group<64;++group) {
        uint32_t sums[48];
        for (unsigned x=0;x<48;x+=8) {
            unsigned i=48*group+x;
            uint16x8_t v0=vmovl_u8(vld1_u8(a+i)),v1=vaddl_u8(vld1_u8(b+i),vld1_u8(c+i));
            uint16x8_t v2=vmovl_u8(vld1_u8(d+i)),v3=vmovl_u8(vld1_u8(e+i));
            uint32x4_t lo=vmull_n_u16(vget_low_u16(v1),239);
            uint32x4_t hi=vmull_high_n_u16(v1,239);
            lo=vmlal_n_u16(lo,vget_low_u16(v0),first);
            hi=vmlal_high_n_u16(hi,v0,first);
            lo=vmlal_n_u16(lo,vget_low_u16(v2),fourth);
            hi=vmlal_high_n_u16(hi,v2,fourth);
            lo=vmlal_n_u16(lo,vget_low_u16(v3),last);
            hi=vmlal_high_n_u16(hi,v3,last);
            vst1q_u32(sums+x,lo);
            vst1q_u32(sums+x+4,hi);
        }
        for (unsigned i=0;i<5;++i) {
            const uint32_t *q=sums+9*i;
            for (unsigned k=0;k<3;++k) {
                uint32_t n=(5-i)*q[k]+5*(q[3+k]+q[6+k])+(1+i)*q[9+k];
                dst[group*15+3*i+2-k]=live_mean(n);
            }
        }
    }
}

#else
#include "live_fused.h"
#endif

/* The first block only uses ROW+3*162*16 floats from temp. Its spare
 * tail holds the 3x960 ring until this block is done. Later blocks can
 * reuse this memory immediately. */
enum { RING_OFFSET=ROW+3*162*16 };
_Static_assert((WORK-ACTIVATIONS-RING_OFFSET)*sizeof(float)>=3*960,"live rows");
static inline void live_stem(const struct iq4lv_frame *frame,unsigned row,float *temp) {
    if (row>=120) {
        /* Every input is padded black, including the halo. */
        float32x4_t z=vdupq_n_f32(0);
        for (unsigned x=0;x<160;++x)
            for (unsigned k=0;k<16;k+=4)
                vst1q_f32(temp+x*16+k,vmaxq_f32(z,vld1q_f32(b0+k)));
        return;
    }
    uint8_t *ring=(uint8_t *)(temp+RING_OFFSET);
    unsigned y=row*2;
    live_row(frame,y,ring+(y%3)*960);
    live_row(frame,y+1,ring+((y+1)%3)*960);
    stem(ring,row,temp);
}

#ifdef IQ4LV_TEST
int iq4lv_test_resize(const struct iq4lv_frame *frame,uint8_t *dst,size_t bytes) {
    if (!live_valid(frame) || !dst || bytes<IQ4U_INPUT_BYTES ||
        overlap(frame->rgb,frame->bytes,dst,bytes)) return 0;
    for (unsigned y=0;y<320;++y) live_row(frame,y,dst+960*y);
    return 1;
}
#endif
