/* Freestanding little-endian AArch64. All scratch and result buffers belong to
   the caller and must be disjoint from one another and the read-only input. */
#include <stdint.h>
#include <stddef.h>
#include <arm_neon.h>

enum { BINS=65536, LOW=1669, HIGH=64887, WHITE=65532 };
typedef struct {
    uint64_t n, sum, low, high, white, peak, q[4];
} result;

static void reduce(const uint32_t *h, result *r, uint64_t n) {
    uint64_t count=0;
    unsigned q=0, div=100;
    r->n=n;
    for (unsigned code=0; code<BINS; ++code) {
        uint64_t c=h[code];
        if (!c) continue;
        count+=c;
        r->sum+=code*c;
        r->low+=(code<=LOW)*c;
        r->high+=(code>=HIGH)*c;
        r->white+=(code>=WHITE)*c;
        r->peak=code;
        while (q<4 && count>=n-n/div) {
            r->q[q++]=code;
            div*=10;
        }
    }
}

/* Modes 0: four phase traversals, 1: single raster pass, 2: NEON thresholds
   only (no histogram or quantiles). x,y are absolute origin coordinates. */
int meter(const uint16_t *raw, size_t words, unsigned stride, unsigned x,
          unsigned y, unsigned w, unsigned h, unsigned mode, uint32_t *hist,
          size_t bins, result *out, size_t slots) {
    if (!raw || !out || slots<4 || mode>2 || w<2 || h<2 || w>65535 || h>65535 ||
        x>stride || w>stride-x || (uintptr_t)raw%2 || (uintptr_t)out%8 ||
        words>(UINTPTR_MAX-(uintptr_t)raw)/2 || words<x+w ||
        (size_t)y+h-1>(words-x-w)/stride ||
        (mode!=2 && (!hist || bins<4*BINS || (uintptr_t)hist%4))) return -1;
    for (unsigned i=0;i<4;++i) out[i]=(result){0};
    if (mode!=2) for (unsigned i=0;i<4*BINS;++i) hist[i]=0;
    const uint16_t *base=raw+(size_t)y*stride+x;
    if (mode==0) {
        for (unsigned k=0;k<4;++k) {
            uint32_t *histogram=hist+k*BINS;
            for (unsigned i=(y^(k>>1))&1;i<h;i+=2) {
                const uint16_t *p=base+(size_t)i*stride;
                for (unsigned j=(x^k)&1;j<w;j+=2) ++histogram[p[j]];
            }
        }
    } else for (unsigned i=0;i<h;++i) {
        const uint16_t *p=base+(size_t)i*stride;
        unsigned a=((y+i)&1)*2+(x&1), b=a^1, j=0;
        if (mode==1) {
            uint32_t *left=hist+a*BINS, *right=hist+b*BINS;
            for (;j+1<w;j+=2) {
                ++left[p[j]];
                ++right[p[j+1]];
            }
            if (j<w) ++left[p[j]];
        } else {
            uint32x4_t sum[2]={0};
            uint16x8_t low[2]={0}, high[2]={0}, white[2]={0}, peak[2]={0};
            /* <=4095 increments/lane; each sum lane <=8190*65535. */
            for (;j+15<w;j+=16) {
                uint16x8x2_t pair=vld2q_u16(p+j);
                for (unsigned k=0;k<2;++k) {
                    uint16x8_t v=pair.val[k];
                    sum[k]=vpadalq_u16(sum[k],v);
                    low[k]=vsubq_u16(low[k],vcleq_u16(v,vdupq_n_u16(LOW)));
                    high[k]=vsubq_u16(high[k],vcgeq_u16(v,vdupq_n_u16(HIGH)));
                    white[k]=vsubq_u16(white[k],vcgeq_u16(v,vdupq_n_u16(WHITE)));
                    peak[k]=vmaxq_u16(peak[k],v);
                }
            }
            for (unsigned k=0;k<2;++k) {
                result *r=out+(a^k);
                r->n+=(w+1-k)/2;
                r->sum+=vaddlvq_u32(sum[k]);
                r->low+=vaddlvq_u16(low[k]);
                r->high+=vaddlvq_u16(high[k]);
                r->white+=vaddlvq_u16(white[k]);
                unsigned m=vmaxvq_u16(peak[k]);
                if (r->peak<m) r->peak=m;
            }
            for (;j<w;++j) {
                result *r=out+(a^(j&1));
                unsigned v=p[j];
                r->sum+=v; r->low+=v<=LOW; r->high+=v>=HIGH; r->white+=v>=WHITE;
                if (r->peak<v) r->peak=v;
            }
        }
    }
    if (mode!=2) for (unsigned k=0;k<4;++k) {
        size_t rows=(h+1-((y^(k>>1))&1))/2, cols=(w+1-((x^k)&1))/2;
        reduce(hist+k*BINS,out+k,rows*cols);
    }
    return 0;
}
