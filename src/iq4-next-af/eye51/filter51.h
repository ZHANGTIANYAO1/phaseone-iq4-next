#ifndef IQ4AF_FILTER51_H
#define IQ4AF_FILTER51_H
#include <float.h>
#include <stdint.h>
#include <string.h>
#if FLT_RADIX != 2 || FLT_MANT_DIG != 24 || FLT_MAX_EXP != 128 || FLT_MIN_EXP != -125
#error Binary32 required
#endif
_Static_assert(sizeof(float)==sizeof(uint32_t),"require 32-bit float");

/* Each argument points to at least 32 readable IEEE binary32 values.
 * A zero result requests the original validation and scoring path.
 * For valid cls <= 1, obj below the rounded threshold guarantees
 * round_to_nearest(cls * obj) is below that same threshold.
 * Unsigned order agrees with nonnegative finite binary32 values.
 * Negative zero, negatives, infinities and NaNs all force fallback. */
static inline uint32_t iq4af_bits51(const float *x) {
    uint32_t u;
    memcpy(&u,x,sizeof u);
    return u;
}
static inline int iq4af_scalar51(const float *cls,const float *obj) {
    const float threshold=.86f*.86f;
    const uint32_t limit=iq4af_bits51(&threshold);
    for (unsigned i=0;i<32;++i)
        if (iq4af_bits51(cls+i)>UINT32_C(0x3f800000) || iq4af_bits51(obj+i)>=limit)
            return 0;
    return 1;
}
#if defined(__aarch64__) && defined(__ARM_NEON) && !defined(IQ4AF_FORCE_SCALAR51)
#include <arm_neon.h>
static inline uint32x4_t iq4af_max32_51(const float *p) {
    uint32x4_t a=vreinterpretq_u32_f32(vld1q_f32(p));
    for(unsigned i=4;i<32;i+=4)
        a=vmaxq_u32(a,vreinterpretq_u32_f32(vld1q_f32(p+i)));
    return a;
}
static inline int iq4af_skip51(const float *cls,const float *obj) {
    uint32x4_t a=iq4af_max32_51(cls),b=iq4af_max32_51(obj);
    uint32x4_t invalid=vcgtq_u32(a,vdupq_n_u32(0x3f800000u));
    uint32x4_t examine=vcgeq_u32(b,vreinterpretq_u32_f32(vdupq_n_f32(.86f*.86f)));
    return vmaxvq_u32(vorrq_u32(invalid,examine))==0;
}
#else
static inline int iq4af_skip51(const float *cls,const float *obj) {
    return iq4af_scalar51(cls,obj);
}
#endif
#endif
