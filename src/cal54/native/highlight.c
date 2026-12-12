#include "highlight.h"
#if defined(__aarch64__) && defined(__ARM_NEON) && !defined(H54_SCALAR)
#include <arm_neon.h>
#define H54_SIMD 1
#else
#define H54_SIMD 0
#endif
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error CFA16LE requires little-endian samples
#endif
_Static_assert(sizeof(h54_result)==17*8,"report layout");
typedef struct { unsigned black,white,low,high,half; } levels;
static inline unsigned lo(unsigned a,unsigned b){return a<b?a:b;}
static inline unsigned hi(unsigned a,unsigned b){return a>b?a:b;}
size_t h54_words(uint32_t w){return w>=4 && w<=65535 ? 3u*(w+4u) : 0;}
static int overlaps(uintptr_t a,size_t n,uintptr_t b,size_t m){
    return a<b? b-a<n : a-b<m;
}
static inline void pixel(const uint16_t *u,const uint16_t *c,const uint16_t *d,
                         levels t,h54_result *r){
    unsigned v=c[0],right=c[2];
    ++r->n;
    r->maximum=hi((unsigned)r->maximum,v);
    r->below_black+=v<t.black;
    r->equal_black+=v==t.black;
    r->below_or_equal_one+=v<=t.low;
    r->exact_low_boundary+=v==t.low;
    unsigned forward=hi(hi(d[-2],d[0]),hi(d[2],right));
    r->adjacent_pair_peak=hi((unsigned)r->adjacent_pair_peak,lo(v,forward));
    r->block_2x2_peak=hi((unsigned)r->block_2x2_peak,lo(lo(v,right),lo(d[0],d[2])));
    if(v>=t.high){
        unsigned best=hi(forward,hi(hi(u[-2],u[0]),hi(u[2],c[-2])));
        ++r->above_or_equal_99;
        r->at_or_above_white+=v>=t.white;
        r->above_white+=v>t.white;
        r->full_code+=v==65535;
        r->supported99+=best>=t.high;
        r->high_with_half_neighbor+=best>=t.half;
        r->white_with_white_neighbor+=lo(v,best)>=t.white;
    }
}
#if H54_SIMD
/* Alternating lanes belong to opposite column parities. A row has at most
 * 8191 complete vectors, so none of the u16 running counts can overflow. */
typedef uint16x8_t vector;
static inline uint32_t sum(vector v,unsigned k){
    return vaddlv_u16(vget_low_u16(k?vuzp2q_u16(v,v):vuzp1q_u16(v,v)));
}
static inline uint16_t peak(vector v,unsigned k){
    return vmaxv_u16(vget_low_u16(k?vuzp2q_u16(v,v):vuzp1q_u16(v,v)));
}
static unsigned row8(const uint16_t *u,const uint16_t *c,const uint16_t *d,
                     unsigned w,levels t,h54_result *out,unsigned phase){
    vector black=vdupq_n_u16(t.black),white=vdupq_n_u16(t.white);
    vector low=vdupq_n_u16(t.low),high=vdupq_n_u16(t.high);
    vector half=vdupq_n_u16(t.half),full=vdupq_n_u16(65535);
    vector lt={0},eq={0},le={0},at={0},ge={0},wh={0},gt={0},sat={0};
    vector linked={0},near={0},clipped={0},maximum={0},pair={0},square={0};
    unsigned i=0;
    for(;i+8<=w;i+=8){
        vector v=vld1q_u16(c+i),right=vld1q_u16(c+i+2);
        vector leftdown=vld1q_u16(d+i-2),down=vld1q_u16(d+i),rightdown=vld1q_u16(d+i+2);
        vector forward=vmaxq_u16(vmaxq_u16(leftdown,down),vmaxq_u16(rightdown,right));
        pair=vmaxq_u16(pair,vminq_u16(v,forward));
        square=vmaxq_u16(square,vminq_u16(vminq_u16(v,right),vminq_u16(down,rightdown)));
        maximum=vmaxq_u16(maximum,v);
        lt=vsubq_u16(lt,vcltq_u16(v,black));eq=vsubq_u16(eq,vceqq_u16(v,black));
        le=vsubq_u16(le,vcleq_u16(v,low));at=vsubq_u16(at,vceqq_u16(v,low));
        if(vmaxvq_u16(v)>=t.high){
            vector up=vmaxq_u16(vld1q_u16(u+i-2),vld1q_u16(u+i));
            vector back=vmaxq_u16(up,vmaxq_u16(vld1q_u16(u+i+2),vld1q_u16(c+i-2)));
            vector best=vmaxq_u16(forward,back),mn=vminq_u16(best,v);
            vector hit=vcgeq_u16(v,high);
            ge=vsubq_u16(ge,hit);wh=vsubq_u16(wh,vcgeq_u16(v,white));
            gt=vsubq_u16(gt,vcgtq_u16(v,white));sat=vsubq_u16(sat,vceqq_u16(v,full));
            linked=vsubq_u16(linked,vcgeq_u16(mn,high));
            near=vsubq_u16(near,vandq_u16(hit,vcgeq_u16(best,half)));
            clipped=vsubq_u16(clipped,vcgeq_u16(mn,white));
        }
    }
    for(unsigned k=0;k<2;k++){
        h54_result *r=out+(phase^k);
        r->n+=i/2;
        r->below_black+=sum(lt,k);r->equal_black+=sum(eq,k);
        r->below_or_equal_one+=sum(le,k);r->exact_low_boundary+=sum(at,k);
        r->above_or_equal_99+=sum(ge,k);r->at_or_above_white+=sum(wh,k);
        r->above_white+=sum(gt,k);r->full_code+=sum(sat,k);
        r->supported99+=sum(linked,k);r->high_with_half_neighbor+=sum(near,k);
        r->white_with_white_neighbor+=sum(clipped,k);
        r->maximum=hi((unsigned)r->maximum,peak(maximum,k));
        r->adjacent_pair_peak=hi((unsigned)r->adjacent_pair_peak,peak(pair,k));
        r->block_2x2_peak=hi((unsigned)r->block_2x2_peak,peak(square,k));
    }
    return i;
}
#endif
static void load(uint16_t *dst,const uint16_t *src,unsigned w){
    dst[-2]=dst[-1]=dst[w]=dst[w+1]=0;
    if(src)for(unsigned i=0;i<w;i++)dst[i]=src[i];
    else for(unsigned i=0;i<w;i++)dst[i]=0;
}
int h54_scan(const uint16_t *src,size_t words,uint32_t stride,uint32_t width,uint32_t height,
             uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint32_t black,uint32_t white,
             unsigned simd,uint16_t *scratch,size_t capacity,h54_result *out,size_t slots){
    size_t need=h54_words(w);
    uintptr_t a=(uintptr_t)src,b=(uintptr_t)scratch,c=(uintptr_t)out;
    if(!a || !b || !c || a%2 || b%2 || c%_Alignof(h54_result) || simd>H54_SIMD ||
       !need || capacity<need || slots<4 || width>stride || !height || h<4 || h>65535 ||
       x>width || w>width-x || y>height || h>height-y ||
       !black || white>65535 || white<=black || white-black<100 ||
       words>(UINTPTR_MAX-a)/2 || words<width || (height-1)>(words-width)/stride ||
       capacity>(UINTPTR_MAX-b)/2 || slots>(UINTPTR_MAX-c)/sizeof *out ||
       overlaps(a,2*words,b,2*capacity) || overlaps(a,2*words,c,slots*sizeof *out) ||
       overlaps(b,2*capacity,c,slots*sizeof *out))return -1;
    unsigned span=white-black;
    levels t={black,white,black+span/100,white-span/100,black+(span+1)/2};
    for(unsigned k=0;k<4;k++)out[k]=(h54_result){0};
    for(unsigned parity=0;parity<2;parity++){
        uint16_t *u=scratch+2,*m=u+w+4,*d=m+w+4;
        unsigned phase=2*((y+parity)&1)+(x&1);
        load(u,NULL,w);
        load(m,src+(size_t)(y+parity)*stride+x,w);
        for(unsigned row=parity;row<h;row+=2){
            load(d,row+2<h?src+((size_t)y+row+2)*stride+x:NULL,w);
            unsigned j=0;
#if H54_SIMD
            if(simd)j=row8(u,m,d,w,t,out,phase);
#endif
            for(;j<w;j++)pixel(u+j,m+j,d+j,t,out+(phase^(j&1)));
            uint16_t *tmp=u;u=m;m=d;d=tmp;
        }
    }
    for(unsigned k=0;k<4;k++){
        out[k].isolated99=out[k].above_or_equal_99-out[k].supported99;
        out[k].exactly_white=out[k].at_or_above_white-out[k].above_white;
    }
    return 0;
}
