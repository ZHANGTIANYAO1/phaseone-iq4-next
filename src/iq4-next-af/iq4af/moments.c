/* Bit-exact uint16 Sobel/HH moments for the offline image-review tool.
 *
 * Input is a packed native-endian, aligned uint16 plane.  native.py packs
 * strided CFA, transposed, reversed, and unaligned views before calling here.
 * No padding is assumed or read: each vector covers four valid 3x3 centers,
 * and each row's remainder is scalar.  The last vector's right-hand load is
 * bounded by the final input column.  No pixel outside this plane is touched.
 *
 * Signed 32-bit differences cover the full uint16 domain.  Products are
 * signed 64-bit and accumulators unsigned 64-bit.  The API bounds the count
 * so both results also fit INT64_MAX, matching sharpness.moments' numpy sum.
 */
#include <stddef.h>
#include <stdint.h>
#include <limits.h>

#if defined(__aarch64__) || defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#define IQ4AF_NEON 1
#else
#define IQ4AF_NEON 0
#endif

/* HH has positive coefficient sum 8 and negative coefficient sum -8. */
#define IQ4AF_MAX_HH2 UINT64_C(274869518400)
#define IQ4AF_MAX_CENTERS ((uint64_t)INT64_MAX / IQ4AF_MAX_HH2)

static int check_shape(const uint16_t *p, size_t h, size_t w,
                       uint64_t *gradient, uint64_t *high) {
    if (!p || !gradient || !high || h < 3 || w < 3) return -1;
    if (w > SIZE_MAX / h || h * w > SIZE_MAX / sizeof(uint16_t)) return -1;
    if ((uint64_t)(h - 2) > IQ4AF_MAX_CENTERS / (uint64_t)(w - 2)) return -1;
    *gradient = 0;
    *high = 0;
    return 0;
}

static void center(const uint16_t *top, const uint16_t *middle,
                   const uint16_t *bottom, size_t x,
                   uint64_t *gradient, uint64_t *high) {
    const int32_t a = top[x - 1], b = top[x], c = top[x + 1];
    const int32_t d = middle[x - 1], e = middle[x], f = middle[x + 1];
    const int32_t g = bottom[x - 1], h = bottom[x], i = bottom[x + 1];
    const int32_t gx = c - a + 2 * (f - d) + i - g;
    const int32_t gy = g - a + 2 * (h - b) + i - c;
    const int32_t hh = a + c + g + i - 2 * (b + d + f + h) + 4 * e;
    *gradient += (uint64_t)((int64_t)gx * gx) + (uint64_t)((int64_t)gy * gy);
    *high += (uint64_t)((int64_t)hh * hh);
}

int iq4af_moments_scalar(const uint16_t *p, size_t height, size_t width,
                         uint64_t *gradient, uint64_t *high) {
    if (check_shape(p, height, width, gradient, high)) return -1;
    uint64_t gs = 0, hs = 0;
    for (size_t y = 1; y < height - 1; ++y) {
        const uint16_t *top = p + (y - 1) * width;
        const uint16_t *middle = p + y * width;
        const uint16_t *bottom = p + (y + 1) * width;
        for (size_t x = 1; x < width - 1; ++x)
            center(top, middle, bottom, x, &gs, &hs);
    }
    *gradient = gs;
    *high = hs;
    return 0;
}

int iq4af_has_neon(void) { return IQ4AF_NEON; }

#if IQ4AF_NEON
static int32x4_t load4(const uint16_t *p) {
    return vreinterpretq_s32_u32(vmovl_u16(vld1_u16(p)));
}

static uint64x2_t square4(int32x4_t v) {
    int64x2_t lo = vmull_s32(vget_low_s32(v), vget_low_s32(v));
    int64x2_t hi = vmull_s32(vget_high_s32(v), vget_high_s32(v));
    return vaddq_u64(vreinterpretq_u64_s64(lo), vreinterpretq_u64_s64(hi));
}

int iq4af_moments_neon(const uint16_t *p, size_t height, size_t width,
                       uint64_t *gradient, uint64_t *high) {
    if (check_shape(p, height, width, gradient, high)) return -1;
    uint64x2_t grad_sum = vdupq_n_u64(0);
    uint64x2_t high_sum = vdupq_n_u64(0);
    uint64_t scalar_grad = 0, scalar_high = 0;
    for (size_t y = 1; y < height - 1; ++y) {
        const uint16_t *top = p + (y - 1) * width;
        const uint16_t *middle = p + y * width;
        const uint16_t *bottom = p + (y + 1) * width;
        size_t x = 1;
        /* x..x+3 are centers; x+4 is the furthest right input. */
        for (; width - 1 - x >= 4; x += 4) {
            int32x4_t a = load4(top + x - 1), b = load4(top + x);
            int32x4_t c = load4(top + x + 1);
            int32x4_t d = load4(middle + x - 1), e = load4(middle + x);
            int32x4_t f = load4(middle + x + 1);
            int32x4_t g = load4(bottom + x - 1), h = load4(bottom + x);
            int32x4_t i = load4(bottom + x + 1);
            int32x4_t gx = vaddq_s32(vsubq_s32(c, a), vsubq_s32(i, g));
            gx = vaddq_s32(gx, vshlq_n_s32(vsubq_s32(f, d), 1));
            int32x4_t gy = vaddq_s32(vsubq_s32(g, a), vsubq_s32(i, c));
            gy = vaddq_s32(gy, vshlq_n_s32(vsubq_s32(h, b), 1));
            int32x4_t hh = vaddq_s32(vaddq_s32(a, c), vaddq_s32(g, i));
            int32x4_t sides = vaddq_s32(vaddq_s32(b, d), vaddq_s32(f, h));
            hh = vsubq_s32(hh, vshlq_n_s32(sides, 1));
            hh = vaddq_s32(hh, vshlq_n_s32(e, 2));
            grad_sum = vaddq_u64(grad_sum, vaddq_u64(square4(gx), square4(gy)));
            high_sum = vaddq_u64(high_sum, square4(hh));
        }
        for (; x < width - 1; ++x)
            center(top, middle, bottom, x, &scalar_grad, &scalar_high);
    }
    *gradient = scalar_grad + vgetq_lane_u64(grad_sum, 0) + vgetq_lane_u64(grad_sum, 1);
    *high = scalar_high + vgetq_lane_u64(high_sum, 0) + vgetq_lane_u64(high_sum, 1);
    return 0;
}
#endif
