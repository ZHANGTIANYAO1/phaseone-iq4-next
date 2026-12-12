#include "stream.h"
#if defined(__aarch64__) && defined(__ARM_NEON) && !defined(P56_SCALAR)
#include <arm_neon.h>
#define SIMD56 1
#else
#define SIMD56 0
#endif
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error Requires little-endian CFA16
#endif
typedef __int128 I;
_Static_assert(sizeof(phase56)==19*8,"layout");
static i128_56 split(I v){return (i128_56){(uint64_t)v,(int64_t)(v>>64)};}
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
#if SIMD56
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
static i128_56 lag(I prod,I n,I sum,I ends,I pairs){
    return split(prod*n*n-sum*(2*sum-ends)*n+pairs*sum*sum);
}
int pair56(source56 read_pair,void *context,uint32_t width,uint32_t height,
    uint32_t x,uint32_t y,uint32_t w,uint32_t h,const uint16_t clip[4],
    uint32_t neon,int32_t *scratch,size_t count,phase56 *result,size_t slots){
    if(!read_pair || neon>SIMD56 || width>65536 || height>65536 ||
       w<4 || h<4 || w>width || h>height || x>width-w || y>height-h ||
       count<4*w || slots<4 || slots>SIZE_MAX/19)return P56_INVALID;
    const void *ptr[5]={clip,scratch,result};
    const size_t align[5]={2,4,8,2,2};
    size_t sizes[]={4,count,slots*19};
    if(!disjoint(ptr,sizes,align,3))return P56_INVALID;
    phase56 pending[4];
    moments sums[4]={0};
    uint16_t thresholds[4];
    for(unsigned k=0;k<4;k++){
        if(clip[k]<2)return P56_INVALID;
        thresholds[k]=clip[k];
        pending[k]=(phase56){.rows=(h+1-((k>>1)^(y&1)))/2,.cols=(w+1-((k^x)&1))/2};
    }
    for(unsigned i=0;i<4*w;i++)scratch[i]=0;
    for(unsigned done=0;done<h;){
        strip56 pair[2]={0};
        if(read_pair(context,x,y+done,w,h-done,pair))return P56_READ;
        size_t len[]={4,count,slots*19,pair[0].samples,pair[1].samples};
        for(unsigned k=0;k<2;k++){
            const strip56 *t=pair+k;
            if(t->x!=x || t->y!=y+done || t->w!=w || !t->h || t->h>h-done ||
               t->h!=pair[0].h || t->stride<w ||
               t->samples<(uint64_t)(t->h-1)*t->stride+w)return P56_STRIP;
            ptr[k+3]=t->pixels;
        }
        if(!disjoint(ptr,len,align,5))return P56_STRIP;
        for(unsigned r=0;r<pair[0].h;r++){
            unsigned j=done+r,par=(y+j)&1;
            const uint16_t *a=pair[0].pixels+(size_t)r*pair[0].stride;
            const uint16_t *b=pair[1].pixels+(size_t)r*pair[1].stride;
            int32_t *cols=scratch+2*w*par,*prev=cols+w;
            moments *m=sums+2*par;
            phase56 *p=pending+2*par;
            uint16_t limit[2]={thresholds[2*par+(x&1)],thresholds[2*par+1-(x&1)]};
            unsigned i=0;
            line l[2]={0};
#if SIMD56
            if(neon)i=scan8(a,b,w,limit,cols,prev,l);
#endif
            for(;i<w;i++){
                line *q=l+(i&1);
                int64_t u=a[i],v=b[i],d=u-v;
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
                if(j<2 || j+2>=h)m[k].edges_y+=d;
            }
        }
        done+=pair[0].h;
    }
    for(unsigned par=0;par<2;par++){
        int32_t *cols=scratch+2*w*par;
        for(unsigned i=0;i<w;i++)sums[2*par+((i+x)&1)].cc+=(I)cols[i]*cols[i];
    }
    for(unsigned k=0;k<4;k++){
        phase56 *t=pending+k;
        moments m=sums[k];
        I n=t->rows*t->cols,s=t->a-t->b;
        I total=n*t->square-s*s,row=t->rows*m.rr-s*s,col=t->cols*m.cc-s*s;
        t->total=split(total); t->row=split(row); t->col=split(col);
        t->residual=split(total-row-col);
        t->xlag=lag(m.lx,n,s,m.edges_x,n-t->rows);
        t->ylag=lag(m.ly,n,s,m.edges_y,n-t->cols);
        result[k]=*t;
    }
    return 0;
}
