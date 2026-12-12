/* Private offline guard for a stationary subject. Work on the single
 * grayscale window already used for the edge score, never a second eye. */
#ifndef IQ4LV_STRUCTURE_H
#define IQ4LV_STRUCTURE_H
#include <stdint.h>
struct eye_layout { uint8_t wide[64], inner[64], core[64]; };

static void cell_map(const uint8_t *gray, unsigned d, unsigned step, uint8_t *map) {
    const unsigned start=(d-8*step)/2, area=step*step;
    gray += start*(d+1);
    if (step==1) {
        for (unsigned y=0; y<8; ++y) memcpy(map+y*8, gray+y*d, 8);
        return;
    }
    for (unsigned y=0; y<8; ++y)
        for (unsigned x=0; x<8; ++x) {
            const uint8_t *p=gray+step*(y*d+x);
            unsigned sum=0;
            for (unsigned j=0; j<step; ++j)
                for (unsigned i=0; i<step; ++i) sum+=p[j*d+i];
            map[y*8+x]=(uint8_t)((sum+area/2)/area);
        }
}

static void eye_layout_read(struct eye_layout *out,const uint8_t *gray,unsigned d) {
    const unsigned step=d/8;
    cell_map(gray,d,1,out->core);
    if (step<4) memcpy(out->inner,out->core,64);
    else cell_map(gray,d,step/2,out->inner);
    if (step==1) memcpy(out->wide,out->core,64);
    else cell_map(gray,d,step,out->wide);
}

/* Require positive normalized correlation. N^2 * variance is bounded
 * by 4096 * 255^2 / 4. All products, including x100, fit uint64_t. */
static int correlated(const uint8_t *a,const uint8_t *b,unsigned min_sq_percent) {
    uint32_t x=0,y=0,xx=0,yy=0,xy=0;
    for (unsigned i=0; i<64; ++i) {
        unsigned p=a[i],q=b[i];
        x+=p; y+=q; xx+=p*p; yy+=q*q; xy+=p*q;
    }
    if (64*xy<=x*y) return 0;
    uint64_t c=64*xy-x*y, vx=64*xx-x*x, vy=64*yy-y*y;
    return 100*c*c >= min_sq_percent*vx*vy;
}

static int unchanged(const struct eye_layout *seed,const struct eye_layout *peak,
                     const struct eye_layout *now,int returning) {
    if (!correlated(seed->wide,now->wide,49) ||
        !correlated(seed->inner,now->inner,25)) return 0;
    /* Defocus can strongly attenuate the 8x8 core during travel.
     * Compare fine structure only on return to the measured peak. */
    return !returning || (correlated(peak->wide,now->wide,72) &&
                          correlated(peak->inner,now->inner,64) &&
                          correlated(peak->core,now->core,25));
}
#endif
