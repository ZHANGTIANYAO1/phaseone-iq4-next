/* A tint change in a sparse 4x4 grid is cheap to reject even on a
 * defocused frame. The test does not infer identity or actual occlusion. */
static unsigned color_distance(const struct iq4lv_frame *f,unsigned cx,unsigned cy) {
    unsigned sum=0;
    for (unsigned j=0; j<4; ++j) {
        const uint8_t *row=f->rgb+(size_t)(cy-4+j*2)*f->stride+3*(cx-4);
        for (unsigned k=0; k<4; ++k) {
            const uint8_t *p=row+k*6;
            sum+=p[0]>p[1]?p[0]-p[1]:p[1]-p[0];
            sum+=p[1]>p[2]?p[1]-p[2]:p[2]-p[1];
        }
    }
    return sum;
}

/* Only for a marginally shifted return. Reuse original gray samples.
 * Test fine detail first, then demand the same offset in the wider area.
 * No shifting of the score window or change to the independent peak. */
static int close_return(const uint8_t *g,unsigned d,const struct eye_layout *peak) {
    unsigned step=d/16;
    if (step<2) return 0;
    uint8_t fine[64],inner[64];
    for (int dy=-2; dy<=2; ++dy) for (int dx=-2; dx<=2; ++dx) {
        if (!dx && !dy) continue;
        int center=(int)((d-8)/2),start=(int)((d-8*step)/2);
        for (unsigned j=0; j<8; ++j)
            memcpy(fine+8*j, g+(center+dy+j)*d+(center+dx), 8);
        if (!correlated(peak->core,fine,64)) continue;
        const unsigned area=step*step;
        for (unsigned y=0; y<8; ++y) for (unsigned x=0; x<8; ++x) {
            unsigned sum=0;
            const uint8_t *p=g+(start+dy+y*step)*d+(start+dx+x*step);
            for (unsigned j=0; j<step; ++j) for (unsigned i=0; i<step; ++i)
                sum+=p[j*d+i];
            inner[8*y+x]=(sum+area/2)/area;
        }
        if (correlated(peak->inner,inner,81)) return 1;
    }
    return 0;
}
