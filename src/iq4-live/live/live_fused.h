/* One 48-byte RGB group covers exactly 5 BGR output pixels. Assemble
 * each of the four horizontal taps for all 15 channels simultaneously.
 * The unused final lane is never stored. Weights sum to 16 in each lane. */
static inline uint16x8x2_t live_horizontal(const uint8_t *rgb) {
    const uint8x16_t offsets={2,1,0,11,10,9,20,19,18,29,28,27,38,37,36,0};
    const uint8x16_t wa={5,5,5,4,4,4,3,3,3,2,2,2,1,1,1,5};
    const uint8x16_t wd={1,1,1,2,2,2,3,3,3,4,4,4,5,5,5,1};
    uint8x16x3_t t=vld1q_u8_x3(rgb);
    uint8x16_t a=vqtbl3q_u8(t,offsets);
    uint8x16_t b=vqtbl3q_u8(t,vaddq_u8(offsets,vdupq_n_u8(3)));
    uint8x16_t c=vqtbl3q_u8(t,vaddq_u8(offsets,vdupq_n_u8(6)));
    uint8x16_t d=vqtbl3q_u8(t,vaddq_u8(offsets,vdupq_n_u8(9)));
    uint16x8_t lo=vmulq_n_u16(vaddl_u8(vget_low_u8(b),vget_low_u8(c)),5);
    uint16x8_t hi=vmulq_n_u16(vaddl_high_u8(b,c),5);
    lo=vmlal_u8(lo,vget_low_u8(a),vget_low_u8(wa));
    hi=vmlal_high_u8(hi,a,wa);
    lo=vmlal_u8(lo,vget_low_u8(d),vget_low_u8(wd));
    hi=vmlal_high_u8(hi,d,wd);
    return (uint16x8x2_t){{lo,hi}};
}

/* Round halves to even, without a vector division. 12224=64*191.
 * x=floor((sum+6112)/64) <= 48800. Since 87839*191=2^24+33,
 * x*87839 still fits uint32 and its excess before truncation is
 * <1/191. Detect exact ties against the original unshifted sum. */
static inline uint32x4_t live_div(uint32x4_t sum) {
    uint32x4_t t=vaddq_u32(sum,vdupq_n_u32(6112));
    uint32x4_t q=vshrq_n_u32(vmulq_n_u32(vshrq_n_u32(t,6),87839),24);
    uint32x4_t tie=vceqq_u32(t,vmulq_n_u32(q,12224));
    return vsubq_u32(q,vandq_u32(tie,vandq_u32(q,vdupq_n_u32(1))));
}

static inline uint8x8_t live_mix(uint16x8_t a,uint16x8_t mid,uint16x8_t d,uint16x8_t e,
                                 unsigned first,unsigned fourth,unsigned last) {
    uint32x4_t lo=vmull_n_u16(vget_low_u16(mid),239);
    uint32x4_t hi=vmull_high_n_u16(mid,239);
    lo=vmlal_n_u16(lo,vget_low_u16(a),first);
    hi=vmlal_high_n_u16(hi,a,first);
    lo=vmlal_n_u16(lo,vget_low_u16(d),fourth);
    hi=vmlal_high_n_u16(hi,d,fourth);
    lo=vmlal_n_u16(lo,vget_low_u16(e),last);
    hi=vmlal_high_n_u16(hi,e,last);
    return vmovn_u16(vcombine_u16(vmovn_u32(live_div(lo)),vmovn_u32(live_div(hi))));
}

static inline void live_row(const struct iq4lv_frame *f,unsigned y,uint8_t *dst) {
    if (y>=239) {
        memset(dst,0,960);
        return;
    }
    const unsigned start=y*764, top=start/239, first=239-(start-top*239);
    const unsigned rest=764-first-2*239, fourth=rest<239?rest:239, last=rest-fourth;
    const size_t stride=f->stride;
    for (unsigned i=0;i<64;++i) {
        const uint8_t *p=f->rgb+top*stride+i*48;
        uint16x8x2_t a=live_horizontal(p), b=live_horizontal(p+stride);
        uint16x8x2_t c=live_horizontal(p+2*stride), d=live_horizontal(p+3*stride);
        uint16x8x2_t e=last?live_horizontal(p+4*stride):d;
        uint8x8_t lo=live_mix(a.val[0],vaddq_u16(b.val[0],c.val[0]),d.val[0],e.val[0],first,fourth,last);
        uint8x8_t hi=live_mix(a.val[1],vaddq_u16(b.val[1],c.val[1]),d.val[1],e.val[1],first,fourth,last);
        uint8_t packed[16];
        vst1q_u8(packed,vcombine_u8(lo,hi));
        memcpy(dst+15*i,packed,15);
    }
}

#ifdef IQ4LV_TEST
int iq4lv_test_rounding(void) {
    for (uint32_t i=0;i<=255*12224;i+=4) {
        uint32_t v[4]={i,i+1,i+2,i+3};
        vst1q_u32(v,live_div(vld1q_u32(v)));
        for (unsigned k=0;k<4;++k)
            if (v[k]!=live_mean(i+k)) return 0;
    }
    return 1;
}
#endif
