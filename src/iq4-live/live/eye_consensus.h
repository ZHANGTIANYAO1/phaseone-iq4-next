#ifndef IQ4AF_EYE_CONSENSUS
#define IQ4AF_EYE_CONSENSUS
#include <float.h>

#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
/* Skip eight definitely subthreshold scores at once. All anomalous bit
 * patterns (including negative zero) fall through to the scalar checks. */
static inline int iq4af_empty8(const float *p, unsigned n) {
    float32x4_t a=vld1q_f32(p), b=vld1q_f32(p+4);
    float32x4_t c=vld1q_f32(p+n), d=vld1q_f32(p+n+4);
    uint32x4_t ab=vmaxq_u32(vreinterpretq_u32_f32(a),vreinterpretq_u32_f32(b));
    uint32x4_t cd=vmaxq_u32(vreinterpretq_u32_f32(c),vreinterpretq_u32_f32(d));
    uint32x4_t unsafe=vcgtq_u32(vmaxq_u32(ab,cd),vdupq_n_u32(0x3f800000u));
    float32x4_t product=vmaxq_f32(vmulq_f32(a,c),vmulq_f32(b,d));
    uint32x4_t active=vcgeq_f32(product,vdupq_n_f32(.86f*.86f));
    return vmaxvq_u32(vorrq_u32(unsafe,active))==0;
}
#endif

/* Each eye landmark is already present on a face proposal discarded by NMS.
 * Work in squared source-pixel units. Both slots have the same observation
 * count and radius. No sqrt, division, pixel reads or allocated memory.
 * Caution: agreement of related proposals is not a calibrated probability.
 */
struct iq4af_evidence { float error2[2]; unsigned count; };

static inline void iq4af_add(struct iq4af_evidence *q,
                             const float primary_x[2], const float primary_y[2],
                             const float x[2], const float y[2]) {
    for (unsigned z = 0; z < 2; ++z) {
        const float dx = x[z] - primary_x[z], dy = y[z] - primary_y[z];
        q->error2[z] += dx * dx + dy * dy;
    }
    ++q->count;
}

/* 0 = abstain, 1 and 2 are the existing detector's internal target IDs. */
static inline unsigned iq4af_choose(const struct iq4af_evidence *q, unsigned radius) {
    if (!q || !q->count || q->count>=64 || radius<6 || radius>48) return 0;
    const float a = q->error2[0], b = q->error2[1];
    if (a == b || !(a >= 0 && b >= 0 && a <= FLT_MAX && b <= FLT_MAX)) return 0;
    const unsigned best = a > b;
    if (!(q->error2[best] <= .36f * (float)(radius * radius * q->count))) return 0;
    return best + 1;
}
#endif
