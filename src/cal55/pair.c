#include "pair.h"
#if defined(__aarch64__) && defined(__ARM_NEON) && !defined(P55_SCALAR)
#include <arm_neon.h>
#define SIMD55 1
#else
#define SIMD55 0
#endif
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error Requires little-endian CFA16
#endif
typedef __int128 I;
_Static_assert(sizeof(phase55)==19*8,"layout");
static i128_55 split(I v){return (i128_55){(uint64_t)v,(int64_t)(v>>64)};}
typedef struct {int64_t a,b,ca,cb,sq,lx,ly;} line;
typedef struct {I rr,cc; int64_t lx,ly,edges_x,edges_y;} moments;
static int disjoint(const void *ptr[],size_t len[],const size_t unit[],size_t n){
    for(size_t i=0;i<n;i++){
        uintptr_t p=(uintptr_t)ptr[i];
        if(!p || p%unit[i] || len[i]>(UINTPTR_MAX-p)/unit[i])return 0;
        len[i]*=unit[i];
        for(size_t j=0;j<i;j++){
            uintptr_t q=(uintptr_t)ptr[j];
            if(p<q? q-p<len[i] : p-q<len[j])return 0;
        }
    }
    return 1;
}
#if SIMD55
static inline int64x2_t mac(int64x2_t acc,int32x4_t a,int32x4_t b){
    return vmlal_high_s32(vmlal_s32(acc,vget_low_s32(a),vget_low_s32(b)),a,b);
}
/* vld2 reads 4 samples per phase. Each lane accumulates <=8192 u16 codes.
   Column and lag states are signed differences, never signed CFA16. */
static unsigned scan8(const uint16_t *a,const uint16_t *b,unsigned w,
                      const uint16_t *clip,int32_t *cols,int32_t *prev,line *l){
    uint32x4_t sa[2]={0},sb[2]={0},ca[2]={0},cb[2]={0};
    int64x2_t sq[2]={0},lx[2]={0},ly[2]={0};
    int32x4_t left[2]={0};
    unsigned i=0;
    for(;i+8<=w;i+=8){
        uint16x4x2_t av=vld2_u16(a+i),bv=vld2_u16(b+i);
        int32x4x2_t sums=vld2q_s32(cols+i),last=vld2q_s32(prev+i);
        for(unsigned k=0;k<2;k++){
            uint16x4_t u=av.val[k],v=bv.val[k],t=vdup_n_u16(clip[k]);
            int32x4_t d=vreinterpretq_s32_u32(vsubl_u16(u,v));
            sa[k]=vaddw_u16(sa[k],u); sb[k]=vaddw_u16(sb[k],v);
            ca[k]=vaddw_u16(ca[k],vshr_n_u16(vorr_u16(vceqz_u16(u),vcge_u16(u,t)),15));
            cb[k]=vaddw_u16(cb[k],vshr_n_u16(vorr_u16(vceqz_u16(v),vcge_u16(v,t)),15));
            sq[k]=mac(sq[k],d,d);
            lx[k]=mac(lx[k],d,vextq_s32(left[k],d,3));
            ly[k]=mac(ly[k],d,last.val[k]);
            left[k]=last.val[k]=d;
            sums.val[k]=vaddq_s32(sums.val[k],d);
        }
        vst2q_s32(cols+i,sums); vst2q_s32(prev+i,last);
    }
    for(unsigned k=0;k<2;k++)
        l[k]=(line){vaddvq_u32(sa[k]),vaddvq_u32(sb[k]),vaddvq_u32(ca[k]),
              vaddvq_u32(cb[k]),vaddvq_s64(sq[k]),vaddvq_s64(lx[k]),vaddvq_s64(ly[k])};
    return i;
}
#endif
static i128_55 lag(I prod,I n,I sum,I ends,I pairs){
    return split(prod*n*n-sum*(2*sum-ends)*n+pairs*sum*sum);
}
int pair55(const uint16_t *a,size_t na,const uint16_t *b,size_t nb,
    uint32_t stride,uint32_t width,uint32_t height,uint32_t x,uint32_t y,
    uint32_t w,uint32_t h,const uint16_t *clip,uint32_t neon,
    int32_t *scratch,size_t count,phase55 *result,size_t slots){
    if(neon>SIMD55 || width>65536 || height>65536 || stride<width ||
       w<4 || h<4 || w>width || h>height || x>width-w || y>height-h ||
       na<(uint64_t)(height-1)*stride+width || nb<(uint64_t)(height-1)*stride+width ||
       count<2*w || slots<4)return -1;
    const void *ptr[]={a,b,clip,scratch,result};
    size_t len[]={na,nb,4,count,slots};
    /* Result has 8-byte alignment, not sizeof(phase55). */
    if(slots>SIZE_MAX/19)return -1;
    len[4]*=19;
    const size_t align[]={2,2,2,4,8};
    if(!disjoint(ptr,len,align,5))return -1;
    for(unsigned k=0;k<4;k++)if(clip[k]<2)return -1;
    int32_t *cols=scratch,*prev=scratch+w;
    for(unsigned r=0;r<2;r++){
        phase55 *p=result+2*((y+r)&1);
        moments m[2]={0};
        uint16_t limit[2]={clip[p-result+(x&1)],clip[p-result+1-(x&1)]};
        for(unsigned k=0;k<2;k++)
            p[k]=(phase55){.rows=(h+1-r)/2,.cols=(w+1-(k^(x&1)))/2};
        for(unsigned i=0;i<2*w;i++)scratch[i]=0;
        for(unsigned j=r;j<h;j+=2){
            size_t z=(size_t)(j+y)*stride+x;
            unsigned i=0;
            line l[2]={0};
#if SIMD55
            if(neon)i=scan8(a+z,b+z,w,limit,cols,prev,l);
#endif
            for(;i<w;i++){
                line *q=l+(i&1);
                int64_t u=a[z+i],v=b[z+i],d=u-v;
                q->a+=u; q->b+=v; q->sq+=d*d;
                q->ca+=!u || u>=limit[i&1]; q->cb+=!v || v>=limit[i&1];
                if(i>=2)q->lx+=d*prev[i-2];
                q->ly+=d*prev[i];
                cols[i]+=(int32_t)d;
                prev[i]=(int32_t)d;
            }
            for(unsigned k=0;k<2;k++){
                unsigned off=k^(x&1);
                line q=l[off];
                int64_t d=q.a-q.b;
                p[k].a+=q.a; p[k].b+=q.b; p[k].square+=q.sq;
                p[k].clip_a+=q.ca; p[k].clip_b+=q.cb;
                m[k].rr+=(I)d*d;
                m[k].lx+=q.lx; m[k].ly+=q.ly;
                m[k].edges_x+=prev[off]+prev[off+2*(p[k].cols-1)];
                if(j==r || j+2>=h)m[k].edges_y+=d;
            }
        }
        for(unsigned i=0;i<w;i++)m[(i+x)&1].cc+=(I)cols[i]*cols[i];
        for(unsigned k=0;k<2;k++){
            phase55 *t=p+k;
            I n=t->rows*t->cols,s=t->a-t->b;
            I total=n*t->square-s*s,row=t->rows*m[k].rr-s*s,col=t->cols*m[k].cc-s*s;
            t->total=split(total); t->row=split(row); t->col=split(col);
            t->residual=split(total-row-col);
            t->xlag=lag(m[k].lx,n,s,m[k].edges_x,n-t->rows);
            t->ylag=lag(m[k].ly,n,s,m[k].edges_y,n-t->cols);
        }
    }
    return 0;
}
