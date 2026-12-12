#ifndef IQ4_TRIAL_FUSE_H
#define IQ4_TRIAL_FUSE_H
#include <stdint.h>
struct registration {
    int dx,dy;
    uint32_t sad,second,samples;
};
struct counts {
    struct registration shifts[3];
    uint32_t fused,edge,changed,clipped;
};

/* Caller supplies counts and an array of disjoint, readable, pitch*h
 * pixel planes, with a separately owned output. All inputs are immutable.
 *  1 = registered, 0 = bypass/ambiguous alignment, -1 = invalid input.
 * On 0 the reference is copied without changing a single active sample. */
int iq4_trial_fuse(const uint16_t *const planes[],unsigned n,uint16_t *out,
                   int w,int h,int pitch,unsigned sigma,unsigned clip,
                   unsigned enabled,struct counts *report);
#endif
