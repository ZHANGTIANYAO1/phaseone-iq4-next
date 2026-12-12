#include "live_gate.h"
#include "detector.h"
#include "weights.inc"
#include <arm_neon.h>

enum {
    PLANE8 = 40 * 40 * 64,
    PLANE16 = 20 * 20 * 64,
    ACTIVATIONS = PLANE8 + PLANE16 + 10 * 10 * 64,
    ROW = 80 * 64,
    PADDED = (80 + 2) * 64,
    WORK = ACTIVATIONS + ROW + 3 * PADDED
};

size_t iq4lv_network_bytes(void) { return WORK * sizeof(float); }

static int overlap(const void *first, size_t size, const void *second, size_t bytes) {
    uintptr_t low = (uintptr_t)first, high = (uintptr_t)second;
    return size > UINTPTR_MAX - low || bytes > UINTPTR_MAX - high ||
           (low < high + bytes && high < low + size);
}

static float probability(float value) {
    float neg = value > 0 ? -value : value;
    if (neg < -86.0f) return value > 0 ? 1.0f : 0.0f;
    int power = (int)(neg * 1.4426950409f - .5f);
    float rem = (neg - power * .693145751953125f) - power * 1.4286067653e-6f;
    union { uint32_t bits; float value; } scale = {.bits = (uint32_t)(power + 127) << 23};
    float series = 1.0f + rem * (1.0f + rem * (0.5f + rem * (1.0f/6 + rem *
        (1.0f/24 + rem * (1.0f/120 + rem * (1.0f/720 + rem/5040))))));
    float factor = scale.value * series;
    return (value > 0 ? 1.0f : factor) / (1.0f + factor);
}

/* Boundary pixels retain the exact skipped-padding FMA sequence. */
static void stem_one(const uint8_t *source, unsigned row, int col, float *dest) {
    const float32x4_t zero=vdupq_n_f32(0);
    float32x4_t a0=vld1q_f32(b0),a1=vld1q_f32(b0+4);
    float32x4_t a2=vld1q_f32(b0+8),a3=vld1q_f32(b0+12);
    for (int dy=0; dy<3; ++dy) {
        int vertical=(int)row*2+dy-1;
        if (vertical<0) continue;
        for (int dx=0; dx<3; ++dx) {
            int horizontal=col*2+dx-1;
            if (horizontal<0) continue;
            const uint8_t *input=source+((vertical%3)*320+horizontal)*3;
            for (int channel=0; channel<3; ++channel) {
                const float *weight=w0+((dy*3+dx)*3+channel)*16;
                float sample=input[channel];
                a0=vfmaq_n_f32(a0,vld1q_f32(weight),sample);
                a1=vfmaq_n_f32(a1,vld1q_f32(weight+4),sample);
                a2=vfmaq_n_f32(a2,vld1q_f32(weight+8),sample);
                a3=vfmaq_n_f32(a3,vld1q_f32(weight+12),sample);
            }
        }
    }
    vst1q_f32(dest,vmaxq_f32(a0,zero));
    vst1q_f32(dest+4,vmaxq_f32(a1,zero));
    vst1q_f32(dest+8,vmaxq_f32(a2,zero));
    vst1q_f32(dest+12,vmaxq_f32(a3,zero));
}
static void stem(const uint8_t *source, unsigned row, float *dest) {
    const float32x4_t zero=vdupq_n_f32(0);
    stem_one(source,row,0,dest);
    unsigned col=1;
    for (; col+3<160; col+=4) {
        float32x4_t a0_0=vld1q_f32(b0+0);
        float32x4_t a0_1=vld1q_f32(b0+4);
        float32x4_t a0_2=vld1q_f32(b0+8);
        float32x4_t a0_3=vld1q_f32(b0+12);
        float32x4_t a1_0=vld1q_f32(b0+0);
        float32x4_t a1_1=vld1q_f32(b0+4);
        float32x4_t a1_2=vld1q_f32(b0+8);
        float32x4_t a1_3=vld1q_f32(b0+12);
        float32x4_t a2_0=vld1q_f32(b0+0);
        float32x4_t a2_1=vld1q_f32(b0+4);
        float32x4_t a2_2=vld1q_f32(b0+8);
        float32x4_t a2_3=vld1q_f32(b0+12);
        float32x4_t a3_0=vld1q_f32(b0+0);
        float32x4_t a3_1=vld1q_f32(b0+4);
        float32x4_t a3_2=vld1q_f32(b0+8);
        float32x4_t a3_3=vld1q_f32(b0+12);
        for (int dy=0; dy<3; ++dy) {
            int vertical=(int)row*2+dy-1;
            if (vertical<0) continue;
            for (int dx=0; dx<3; ++dx) {
                const uint8_t *input=source+((vertical%3)*320+col*2+dx-1)*3;
                for (int channel=0; channel<3; ++channel) {
                    const float *weight=w0+((dy*3+dx)*3+channel)*16;
                    float32x4_t w0=vld1q_f32(weight+0);
                    float32x4_t w1=vld1q_f32(weight+4);
                    float32x4_t w2=vld1q_f32(weight+8);
                    float32x4_t w3=vld1q_f32(weight+12);
                    float v0=input[channel+0];
                    a0_0=vfmaq_n_f32(a0_0,w0,v0);
                    a0_1=vfmaq_n_f32(a0_1,w1,v0);
                    a0_2=vfmaq_n_f32(a0_2,w2,v0);
                    a0_3=vfmaq_n_f32(a0_3,w3,v0);
                    float v1=input[channel+6];
                    a1_0=vfmaq_n_f32(a1_0,w0,v1);
                    a1_1=vfmaq_n_f32(a1_1,w1,v1);
                    a1_2=vfmaq_n_f32(a1_2,w2,v1);
                    a1_3=vfmaq_n_f32(a1_3,w3,v1);
                    float v2=input[channel+12];
                    a2_0=vfmaq_n_f32(a2_0,w0,v2);
                    a2_1=vfmaq_n_f32(a2_1,w1,v2);
                    a2_2=vfmaq_n_f32(a2_2,w2,v2);
                    a2_3=vfmaq_n_f32(a2_3,w3,v2);
                    float v3=input[channel+18];
                    a3_0=vfmaq_n_f32(a3_0,w0,v3);
                    a3_1=vfmaq_n_f32(a3_1,w1,v3);
                    a3_2=vfmaq_n_f32(a3_2,w2,v3);
                    a3_3=vfmaq_n_f32(a3_3,w3,v3);
                }
            }
        }
        vst1q_f32(dest+(col+0)*16+0,vmaxq_f32(a0_0,zero));
        vst1q_f32(dest+(col+0)*16+4,vmaxq_f32(a0_1,zero));
        vst1q_f32(dest+(col+0)*16+8,vmaxq_f32(a0_2,zero));
        vst1q_f32(dest+(col+0)*16+12,vmaxq_f32(a0_3,zero));
        vst1q_f32(dest+(col+1)*16+0,vmaxq_f32(a1_0,zero));
        vst1q_f32(dest+(col+1)*16+4,vmaxq_f32(a1_1,zero));
        vst1q_f32(dest+(col+1)*16+8,vmaxq_f32(a1_2,zero));
        vst1q_f32(dest+(col+1)*16+12,vmaxq_f32(a1_3,zero));
        vst1q_f32(dest+(col+2)*16+0,vmaxq_f32(a2_0,zero));
        vst1q_f32(dest+(col+2)*16+4,vmaxq_f32(a2_1,zero));
        vst1q_f32(dest+(col+2)*16+8,vmaxq_f32(a2_2,zero));
        vst1q_f32(dest+(col+2)*16+12,vmaxq_f32(a2_3,zero));
        vst1q_f32(dest+(col+3)*16+0,vmaxq_f32(a3_0,zero));
        vst1q_f32(dest+(col+3)*16+4,vmaxq_f32(a3_1,zero));
        vst1q_f32(dest+(col+3)*16+8,vmaxq_f32(a3_2,zero));
        vst1q_f32(dest+(col+3)*16+12,vmaxq_f32(a3_3,zero));
    }
    for (; col<160; ++col) stem_one(source,row,(int)col,dest+col*16);
}

static void project(const float *input, float *dest, unsigned width, unsigned channels,
                    unsigned count, const float *weights, const float *bias) {
    for (unsigned base = 0; base < count; base += 8) {
        float32x4_t first = vld1q_f32(bias + base), second = vld1q_f32(bias + base + 4);
        unsigned col = 0;
        for (; col + 3 < width; col += 4) {
            float32x4_t a0 = first, a1 = second, b0v = first, b1v = second;
            float32x4_t c0 = first, c1 = second, d0 = first, d1 = second;
            const float *feature = input + col * channels;
            for (unsigned chan = 0; chan < channels; ++chan) {
                const float *weight = weights + chan * count + base;
                float32x4_t lo = vld1q_f32(weight), hi = vld1q_f32(weight + 4);
                a0 = vfmaq_n_f32(a0, lo, feature[chan]);
                a1 = vfmaq_n_f32(a1, hi, feature[chan]);
                b0v = vfmaq_n_f32(b0v, lo, feature[chan + channels]);
                b1v = vfmaq_n_f32(b1v, hi, feature[chan + channels]);
                c0 = vfmaq_n_f32(c0, lo, feature[chan + channels * 2]);
                c1 = vfmaq_n_f32(c1, hi, feature[chan + channels * 2]);
                d0 = vfmaq_n_f32(d0, lo, feature[chan + channels * 3]);
                d1 = vfmaq_n_f32(d1, hi, feature[chan + channels * 3]);
            }
            float *out = dest + col * count + base;
            vst1q_f32(out, a0);
            vst1q_f32(out + 4, a1);
            vst1q_f32(out + count, b0v);
            vst1q_f32(out + count + 4, b1v);
            vst1q_f32(out + count * 2, c0);
            vst1q_f32(out + count * 2 + 4, c1);
            vst1q_f32(out + count * 3, d0);
            vst1q_f32(out + count * 3 + 4, d1);
        }
        for (; col < width; ++col) {
            float32x4_t lo = first, hi = second;
            for (unsigned chan = 0; chan < channels; ++chan) {
                const float *weight = weights + chan * count + base;
                lo = vfmaq_n_f32(lo, vld1q_f32(weight), input[col * channels + chan]);
                hi = vfmaq_n_f32(hi, vld1q_f32(weight + 4), input[col * channels + chan]);
            }
            vst1q_f32(dest + col * count + base, lo);
            vst1q_f32(dest + col * count + base + 4, hi);
        }
    }
}

static void depth(const float *ring, float *dest, unsigned row, unsigned width,
                  unsigned count, const float *weights, const float *bias) {
    unsigned stride=(width+2)*count;
    const float *top=ring+row%3*stride;
    const float *mid=ring+(row+1)%3*stride;
    const float *bottom=ring+(row+2)%3*stride;
    const float32x4_t zero=vdupq_n_f32(0);
    for (unsigned channel=0; channel<count; channel+=4) {
        float32x4_t kernel[9];
        for (unsigned index=0; index<9; ++index)
            kernel[index]=vld1q_f32(weights+index*count+channel);
        unsigned col=0;
        for (; col+7<width; col+=8) {
            unsigned offset=col*count+channel;
            float32x4_t a0=vld1q_f32(bias+channel);
            float32x4_t a1=vld1q_f32(bias+channel);
            float32x4_t a2=vld1q_f32(bias+channel);
            float32x4_t a3=vld1q_f32(bias+channel);
            float32x4_t a4=vld1q_f32(bias+channel);
            float32x4_t a5=vld1q_f32(bias+channel);
            float32x4_t a6=vld1q_f32(bias+channel);
            float32x4_t a7=vld1q_f32(bias+channel);
            {
                float32x4_t v0=vld1q_f32(top+offset+count*0);
                float32x4_t v1=vld1q_f32(top+offset+count*1);
                float32x4_t v2=vld1q_f32(top+offset+count*2);
                float32x4_t v3=vld1q_f32(top+offset+count*3);
                float32x4_t v4=vld1q_f32(top+offset+count*4);
                float32x4_t v5=vld1q_f32(top+offset+count*5);
                float32x4_t v6=vld1q_f32(top+offset+count*6);
                float32x4_t v7=vld1q_f32(top+offset+count*7);
                float32x4_t v8=vld1q_f32(top+offset+count*8);
                float32x4_t v9=vld1q_f32(top+offset+count*9);
                a0=vfmaq_f32(a0,v0,kernel[0]);
                a1=vfmaq_f32(a1,v1,kernel[0]);
                a2=vfmaq_f32(a2,v2,kernel[0]);
                a3=vfmaq_f32(a3,v3,kernel[0]);
                a4=vfmaq_f32(a4,v4,kernel[0]);
                a5=vfmaq_f32(a5,v5,kernel[0]);
                a6=vfmaq_f32(a6,v6,kernel[0]);
                a7=vfmaq_f32(a7,v7,kernel[0]);
                a0=vfmaq_f32(a0,v1,kernel[1]);
                a1=vfmaq_f32(a1,v2,kernel[1]);
                a2=vfmaq_f32(a2,v3,kernel[1]);
                a3=vfmaq_f32(a3,v4,kernel[1]);
                a4=vfmaq_f32(a4,v5,kernel[1]);
                a5=vfmaq_f32(a5,v6,kernel[1]);
                a6=vfmaq_f32(a6,v7,kernel[1]);
                a7=vfmaq_f32(a7,v8,kernel[1]);
                a0=vfmaq_f32(a0,v2,kernel[2]);
                a1=vfmaq_f32(a1,v3,kernel[2]);
                a2=vfmaq_f32(a2,v4,kernel[2]);
                a3=vfmaq_f32(a3,v5,kernel[2]);
                a4=vfmaq_f32(a4,v6,kernel[2]);
                a5=vfmaq_f32(a5,v7,kernel[2]);
                a6=vfmaq_f32(a6,v8,kernel[2]);
                a7=vfmaq_f32(a7,v9,kernel[2]);
            }
            {
                float32x4_t v0=vld1q_f32(mid+offset+count*0);
                float32x4_t v1=vld1q_f32(mid+offset+count*1);
                float32x4_t v2=vld1q_f32(mid+offset+count*2);
                float32x4_t v3=vld1q_f32(mid+offset+count*3);
                float32x4_t v4=vld1q_f32(mid+offset+count*4);
                float32x4_t v5=vld1q_f32(mid+offset+count*5);
                float32x4_t v6=vld1q_f32(mid+offset+count*6);
                float32x4_t v7=vld1q_f32(mid+offset+count*7);
                float32x4_t v8=vld1q_f32(mid+offset+count*8);
                float32x4_t v9=vld1q_f32(mid+offset+count*9);
                a0=vfmaq_f32(a0,v0,kernel[3]);
                a1=vfmaq_f32(a1,v1,kernel[3]);
                a2=vfmaq_f32(a2,v2,kernel[3]);
                a3=vfmaq_f32(a3,v3,kernel[3]);
                a4=vfmaq_f32(a4,v4,kernel[3]);
                a5=vfmaq_f32(a5,v5,kernel[3]);
                a6=vfmaq_f32(a6,v6,kernel[3]);
                a7=vfmaq_f32(a7,v7,kernel[3]);
                a0=vfmaq_f32(a0,v1,kernel[4]);
                a1=vfmaq_f32(a1,v2,kernel[4]);
                a2=vfmaq_f32(a2,v3,kernel[4]);
                a3=vfmaq_f32(a3,v4,kernel[4]);
                a4=vfmaq_f32(a4,v5,kernel[4]);
                a5=vfmaq_f32(a5,v6,kernel[4]);
                a6=vfmaq_f32(a6,v7,kernel[4]);
                a7=vfmaq_f32(a7,v8,kernel[4]);
                a0=vfmaq_f32(a0,v2,kernel[5]);
                a1=vfmaq_f32(a1,v3,kernel[5]);
                a2=vfmaq_f32(a2,v4,kernel[5]);
                a3=vfmaq_f32(a3,v5,kernel[5]);
                a4=vfmaq_f32(a4,v6,kernel[5]);
                a5=vfmaq_f32(a5,v7,kernel[5]);
                a6=vfmaq_f32(a6,v8,kernel[5]);
                a7=vfmaq_f32(a7,v9,kernel[5]);
            }
            {
                float32x4_t v0=vld1q_f32(bottom+offset+count*0);
                float32x4_t v1=vld1q_f32(bottom+offset+count*1);
                float32x4_t v2=vld1q_f32(bottom+offset+count*2);
                float32x4_t v3=vld1q_f32(bottom+offset+count*3);
                float32x4_t v4=vld1q_f32(bottom+offset+count*4);
                float32x4_t v5=vld1q_f32(bottom+offset+count*5);
                float32x4_t v6=vld1q_f32(bottom+offset+count*6);
                float32x4_t v7=vld1q_f32(bottom+offset+count*7);
                float32x4_t v8=vld1q_f32(bottom+offset+count*8);
                float32x4_t v9=vld1q_f32(bottom+offset+count*9);
                a0=vfmaq_f32(a0,v0,kernel[6]);
                a1=vfmaq_f32(a1,v1,kernel[6]);
                a2=vfmaq_f32(a2,v2,kernel[6]);
                a3=vfmaq_f32(a3,v3,kernel[6]);
                a4=vfmaq_f32(a4,v4,kernel[6]);
                a5=vfmaq_f32(a5,v5,kernel[6]);
                a6=vfmaq_f32(a6,v6,kernel[6]);
                a7=vfmaq_f32(a7,v7,kernel[6]);
                a0=vfmaq_f32(a0,v1,kernel[7]);
                a1=vfmaq_f32(a1,v2,kernel[7]);
                a2=vfmaq_f32(a2,v3,kernel[7]);
                a3=vfmaq_f32(a3,v4,kernel[7]);
                a4=vfmaq_f32(a4,v5,kernel[7]);
                a5=vfmaq_f32(a5,v6,kernel[7]);
                a6=vfmaq_f32(a6,v7,kernel[7]);
                a7=vfmaq_f32(a7,v8,kernel[7]);
                a0=vfmaq_f32(a0,v2,kernel[8]);
                a1=vfmaq_f32(a1,v3,kernel[8]);
                a2=vfmaq_f32(a2,v4,kernel[8]);
                a3=vfmaq_f32(a3,v5,kernel[8]);
                a4=vfmaq_f32(a4,v6,kernel[8]);
                a5=vfmaq_f32(a5,v7,kernel[8]);
                a6=vfmaq_f32(a6,v8,kernel[8]);
                a7=vfmaq_f32(a7,v9,kernel[8]);
            }
            vst1q_f32(dest+offset+count*0,vmaxq_f32(a0,zero));
            vst1q_f32(dest+offset+count*1,vmaxq_f32(a1,zero));
            vst1q_f32(dest+offset+count*2,vmaxq_f32(a2,zero));
            vst1q_f32(dest+offset+count*3,vmaxq_f32(a3,zero));
            vst1q_f32(dest+offset+count*4,vmaxq_f32(a4,zero));
            vst1q_f32(dest+offset+count*5,vmaxq_f32(a5,zero));
            vst1q_f32(dest+offset+count*6,vmaxq_f32(a6,zero));
            vst1q_f32(dest+offset+count*7,vmaxq_f32(a7,zero));
        }
        for (; col<width; ++col) {
            unsigned offset=col*count+channel;
            float32x4_t value=vld1q_f32(bias+channel);
            value=vfmaq_f32(value,vld1q_f32(top+offset),kernel[0]);
            value=vfmaq_f32(value,vld1q_f32(top+offset+count),kernel[1]);
            value=vfmaq_f32(value,vld1q_f32(top+offset+count*2),kernel[2]);
            value=vfmaq_f32(value,vld1q_f32(mid+offset),kernel[3]);
            value=vfmaq_f32(value,vld1q_f32(mid+offset+count),kernel[4]);
            value=vfmaq_f32(value,vld1q_f32(mid+offset+count*2),kernel[5]);
            value=vfmaq_f32(value,vld1q_f32(bottom+offset),kernel[6]);
            value=vfmaq_f32(value,vld1q_f32(bottom+offset+count),kernel[7]);
            value=vfmaq_f32(value,vld1q_f32(bottom+offset+count*2),kernel[8]);
            vst1q_f32(dest+offset,vmaxq_f32(value,zero));
        }
    }
}

static void reduce(const float *row, float *dest, unsigned width, unsigned count, int second) {
    for (unsigned col = 0; col < width / 2; ++col)
        for (unsigned chan = 0; chan < count; chan += 4) {
            const float *src = row + col * 2 * count + chan;
            float *out = dest + col * count + chan;
            float32x4_t value = vmaxq_f32(vld1q_f32(src), vld1q_f32(src + count));
            if (second) value = vmaxq_f32(value, vld1q_f32(out));
            vst1q_f32(out, value);
        }
}

#include "live_area.h"
static void block(const struct iq4lv_frame *pixels, const float *input, float *dest, float *temp,
                  unsigned width, unsigned channels, unsigned count, int pool,
                  const float *point, const float *offset, const float *kernel, const float *bias) {
    float *ring = temp + ROW;
    unsigned stride = (width + 2) * count;
    for (unsigned index = 0; index < stride; ++index) ring[index] = 0;
    for (unsigned row = 0; row <= width; ++row) {
        float *line = ring + (row + 1) % 3 * stride;
        if (row == width) {
            for (unsigned index = 0; index < stride; ++index) line[index] = 0;
        } else {
            for (unsigned chan = 0; chan < count; ++chan)
                line[chan] = line[(width + 1) * count + chan] = 0;
            if (pixels) live_stem(pixels, row, temp);
            project(pixels ? temp : input + row * width * channels, line + count,
                    width, channels, count, point, offset);
        }
        if (!row) continue;
        unsigned previous = row - 1;
        depth(ring, pool ? temp : dest + previous * width * count, previous,
              width, count, kernel, bias);
        if (pool) reduce(temp, dest + (previous / 2) * (width / 2) * count, width, count, previous & 1);
    }
}

/* Private 80x80 stage: three depthwise convolutions require a one-row
 * lookahead each. Per-row project/depth/reduce use the unchanged kernels.
 * The 40x40x64 pooled plane overwrites the 80x80x16 input in place.
 * Output row y spans original rows 2y and 2y+1. It is first written
 * at t=2y+3, after both input rows have been consumed. */
enum { R32=3*82*32, R64=3*82*64 };
_Static_assert(2*R32 <= PLANE16, "two rings fit in the unused 20x20 plane");
_Static_assert(ROW+R64 <= WORK-ACTIVATIONS, "third ring and full row");
_Static_assert(80*80*16 == PLANE8, "input/output alias extent");
_Static_assert(40*40*10 <= WORK-ACTIVATIONS, "head storage");

static inline void push80(float *ring, const float *in, unsigned y,
                          unsigned channels, unsigned count,
                          const float *weights, const float *bias) {
    unsigned stride=82*count;
    float *line=ring+((y+1)%3)*stride;
    if (y==0)
        for (unsigned j=0;j<stride;++j) ring[j]=0;
    if (y==80) {
        for (unsigned j=0;j<stride;++j) line[j]=0;
        return;
    }
    for (unsigned j=0;j<count;++j) line[j]=line[81*count+j]=0;
    project(in,line+count,80,channels,count,weights,bias);
}

static void stream80(float *plane, float *idle, float *temp) {
    float *a=idle, *b=idle+R32, *c=temp+ROW;
    /* Inject rows 0..79, flush each ring once with a zero row. The
     * following stage consumes the row in temp before reusing it. */
    for (unsigned t=0;t<83;++t) {
        if (t<=80) push80(a,plane+t*80*16,t,16,32,w9,b9);
        if (t<1) continue;
        if (t<=80) depth(a,temp,t-1,80,32,w10,b10);
        if (t<=81) push80(b,temp,t-1,32,32,w12,b12);
        if (t<2) continue;
        if (t<=81) depth(b,temp,t-2,80,32,w13,b13);
        push80(c,temp,t-2,32,64,w15,b15);
        if (t<3) continue;
        unsigned y=t-3;
        depth(c,temp,y,80,64,w16,b16);
        reduce(temp,plane+(y/2)*40*64,80,64,y&1);
    }
}

static void pool_plane(const float *src, float *dest, unsigned width) {
    for (unsigned row = 0; row < width; ++row)
        reduce(src + row * width * 64, dest + (row / 2) * (width / 2) * 64, width, 64, row & 1);
}

static void add_upscaled(const float *src, float *dest, unsigned width) {
    for (unsigned row = 0; row < width; ++row)
        for (unsigned col = 0; col < width; ++col) {
            const float *input = src + (row / 2 * (width / 2) + col / 2) * 64;
            float *out = dest + (row * width + col) * 64;
            for (unsigned chan = 0; chan < 64; chan += 4)
                vst1q_f32(out + chan, vaddq_f32(vld1q_f32(out + chan), vld1q_f32(input + chan)));
        }
}

static void head(const float *input, float *dest, float *temp, int width, int count,
                 const float *point, const float *offset, const float *kernel, const float *bias) {
    for (int pos=0; pos<width*width; pos+=4)
        for (int ch=0; ch<count; ++ch) {
            float32x4_t v0=vdupq_n_f32(0);
            float32x4_t v1=vdupq_n_f32(0);
            float32x4_t v2=vdupq_n_f32(0);
            float32x4_t v3=vdupq_n_f32(0);
            for (int k=0; k<64; k+=4) {
                float32x4_t w=vld1q_f32(point+ch*64+k);
                v0=vfmaq_f32(v0,vld1q_f32(input+(pos+0)*64+k),w);
                v1=vfmaq_f32(v1,vld1q_f32(input+(pos+1)*64+k),w);
                v2=vfmaq_f32(v2,vld1q_f32(input+(pos+2)*64+k),w);
                v3=vfmaq_f32(v3,vld1q_f32(input+(pos+3)*64+k),w);
            }
            temp[(pos+0)*count+ch]=vaddvq_f32(v0)+offset[ch];
            temp[(pos+1)*count+ch]=vaddvq_f32(v1)+offset[ch];
            temp[(pos+2)*count+ch]=vaddvq_f32(v2)+offset[ch];
            temp[(pos+3)*count+ch]=vaddvq_f32(v3)+offset[ch];
        }
    if (count==4) {
        for (int y=0;y<width;++y) for (int x=0;x<width;++x) {
            float32x4_t s0=vld1q_f32(bias+0);
            for (int dy=-1;dy<=1;++dy) {
                if (y+dy<0 || y+dy>=width) continue;
                for (int dx=-1;dx<=1;++dx) {
                    if (x+dx<0 || x+dx>=width) continue;
                    const float *p=temp+((y+dy)*width+x+dx)*count;
                    const float *k=kernel+((dy+1)*3+dx+1)*count;
                    s0=vfmaq_f32(s0,vld1q_f32(p+0),vld1q_f32(k+0));
                }
            }
            vst1q_f32(dest+(y*width+x)*count+0,s0);
        }
        return;
    }
    if (count==10) {
        for (int y=0;y<width;++y) for (int x=0;x<width;++x) {
            float32x4_t s0=vld1q_f32(bias+0);
            float32x4_t s4=vld1q_f32(bias+4);
            float32x2_t s8=vld1_f32(bias+8);
            for (int dy=-1;dy<=1;++dy) {
                if (y+dy<0 || y+dy>=width) continue;
                for (int dx=-1;dx<=1;++dx) {
                    if (x+dx<0 || x+dx>=width) continue;
                    const float *p=temp+((y+dy)*width+x+dx)*count;
                    const float *k=kernel+((dy+1)*3+dx+1)*count;
                    s0=vfmaq_f32(s0,vld1q_f32(p+0),vld1q_f32(k+0));
                    s4=vfmaq_f32(s4,vld1q_f32(p+4),vld1q_f32(k+4));
                    s8=vfma_f32(s8,vld1_f32(p+8),vld1_f32(k+8));
                }
            }
            vst1q_f32(dest+(y*width+x)*count+0,s0);
            vst1q_f32(dest+(y*width+x)*count+4,s4);
            vst1_f32(dest+(y*width+x)*count+8,s8);
        }
        return;
    }
    for (int row = 0; row < width; ++row)
        for (int col = 0; col < width; ++col)
            for (int channel = 0; channel < count; ++channel) {
                float value = bias[channel];
                for (int dy = -1; dy <= 1; ++dy) {
                    if (row + dy < 0 || row + dy >= width) continue;
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (col + dx < 0 || col + dx >= width) continue;
                        int pos = (row + dy) * width + col + dx;
                        value += temp[pos * count + channel] * kernel[((dy + 1) * 3 + dx + 1) * count + channel];
                    }
                }
                dest[(row * width + col) * count + channel] = count == 1 ? probability(value) : value;
            }
}

#define PAIR(first, second) w##first, b##first, w##second, b##second

int iq4lv_network(const struct iq4lv_frame *frame, void *scratch, size_t scratch_bytes, float *output) {
    size_t work = iq4lv_network_bytes(), result = IQ4U_OUTPUT_FLOATS * sizeof(float);
    if (!live_valid(frame) || !scratch || !output || scratch_bytes < work ||
        (uintptr_t)scratch % IQ4U_SCRATCH_ALIGNMENT || (uintptr_t)output % _Alignof(float) ||
        overlap(frame->rgb, frame->bytes, scratch, work) ||
        overlap(frame->rgb, frame->bytes, output, result) ||
        overlap(scratch, work, output, result)) return 0;
    float *fine = scratch, *middle = fine + PLANE8, *coarse = middle + PLANE16;
    float *temp = fine + ACTIVATIONS;
    block(frame, NULL, fine, temp, 160, 16, 16, 1, PAIR(2,3));
    block(NULL, fine, fine, temp, 80, 16, 16, 0, PAIR(6,7));
    stream80(fine, middle, temp);
    block(NULL, fine, fine, temp, 40, 64, 64, 0, PAIR(19,20));
    block(NULL, fine, fine, temp, 40, 64, 64, 0, PAIR(22,23));
    pool_plane(fine, middle, 40);
    block(NULL, middle, middle, temp, 20, 64, 64, 0, PAIR(26,27));
    block(NULL, middle, middle, temp, 20, 64, 64, 0, PAIR(29,30));
    pool_plane(middle, coarse, 20);
    block(NULL, coarse, coarse, temp, 10, 64, 64, 0, PAIR(33,34));
    block(NULL, coarse, coarse, temp, 10, 64, 64, 0, PAIR(36,37));
    block(NULL, coarse, coarse, temp, 10, 64, 64, 0, PAIR(39,40));
    add_upscaled(coarse, middle, 20);
    block(NULL, middle, middle, temp, 20, 64, 64, 0, PAIR(45,46));
    add_upscaled(middle, fine, 40);
    block(NULL, fine, fine, temp, 40, 64, 64, 0, PAIR(51,52));
    head(fine, output, temp, 40, 1, PAIR(54,55));
    head(fine, output + 1600, temp, 40, 1, PAIR(66,67));
    head(fine, output + 3200, temp, 40, 4, PAIR(60,61));
    head(fine, output + 9600, temp, 40, 10, PAIR(72,73));
    output += 1600 * 16;
    head(middle, output, temp, 20, 1, PAIR(56,57));
    head(middle, output + 400, temp, 20, 1, PAIR(68,69));
    head(middle, output + 800, temp, 20, 4, PAIR(62,63));
    head(middle, output + 2400, temp, 20, 10, PAIR(74,75));
    output += 400 * 16;
    head(coarse, output, temp, 10, 1, PAIR(58,59));
    head(coarse, output + 100, temp, 10, 1, PAIR(70,71));
    head(coarse, output + 200, temp, 10, 4, PAIR(64,65));
    head(coarse, output + 600, temp, 10, 10, PAIR(76,77));
    return 1;
}
