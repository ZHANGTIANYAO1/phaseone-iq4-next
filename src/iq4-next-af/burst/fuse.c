#include "fuse.h"
/* Offline 2..4-tile experiment. All thresholds are fixture parameters.
 * No decoding, raw rewriting, deghost guarantee or camera interface. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { STEP=8, MAX_SHIFT=4 };
static unsigned distance(uint16_t p,uint16_t q) {
    return p>q ? p-q : q-p;
}

/* A sparse 2x2 sample per grid point uses all four mosaic phases.
 * Grid positions are shared by all translations. No image pyramid. */
static int align_tile(const uint16_t *first,const uint16_t *next,
                      int w,int h,int pitch,unsigned sigma,struct registration *r) {
    r->sad=r->second=UINT32_MAX;
    for (int dy=-MAX_SHIFT;dy<=MAX_SHIFT;dy+=2) {
        for (int dx=-MAX_SHIFT;dx<=MAX_SHIFT;dx+=2) {
            uint32_t total=0,n=0;
            for (int y=MAX_SHIFT;y<h-MAX_SHIFT-1;y+=STEP) {
                for (int x=MAX_SHIFT;x<w-MAX_SHIFT-1;x+=STEP) {
                    const uint16_t *a=first+y*pitch+x,*b=next+(y+dy)*pitch+x+dx;
                    total+=distance(a[0],b[0])+distance(a[1],b[1])+
                           distance(a[pitch],b[pitch])+distance(a[pitch+1],b[pitch+1]);
                    n+=4;
                }
                if (total>=r->second) break;
            }
            if (total<r->sad) {
                r->second=r->sad;
                r->sad=total; r->samples=n; r->dx=dx; r->dy=dy;
            } else if (total<r->second) r->second=total;
        }
    }
    return r->sad<=r->samples*3u*sigma &&
           r->second-r->sad>=r->samples*sigma;
}

int iq4_trial_fuse(const uint16_t *const planes[],unsigned n,uint16_t *out,
                   int w,int h,int pitch,unsigned sigma,unsigned clip,
                   unsigned enabled,struct counts *report) {
    if (!planes || !report || !out || n<2 || n>4 || enabled>1 ||
        w<32 || h<32 || w>1024 || h>1024 || (w|h)&7 || pitch<w || pitch>2048 ||
        sigma<1 || sigma>4096 || !clip || clip>65535) return -1;
    size_t bytes=(size_t)pitch*h*sizeof(*out);
    uintptr_t dst=(uintptr_t)out;
    if (dst>UINTPTR_MAX-bytes || dst%_Alignof(uint16_t)) return -1;
    for (unsigned i=0;i<n;++i) {
        uintptr_t ptr=(uintptr_t)planes[i];
        if (!ptr || ptr>UINTPTR_MAX-bytes || ptr%_Alignof(uint16_t) ||
            (ptr<dst+bytes && dst<ptr+bytes)) return -1;
        for (unsigned j=0;j<i;++j) {
            uintptr_t prev=(uintptr_t)planes[j];
            if (ptr<prev+bytes && prev<ptr+bytes) return -1;
        }
    }
    *report=(struct counts){0};
    const uint16_t *ref=planes[0];
    int valid=enabled;
    for (unsigned k=1;valid && k<n;++k)
        valid=align_tile(ref,planes[k],w,h,pitch,sigma,&report->shifts[k-1]);
    if (!valid) {
        for (int y=0;y<h;++y) memcpy(out+y*pitch,ref+y*pitch,(size_t)w*2);
        return 0;
    }
    for (int y=0;y<h;y+=STEP) for (int x=0;x<w;x+=STEP) {
        const uint16_t *input[4]={ref+y*pitch+x};
        int stop=0;
        for (unsigned k=1;k<n;++k) {
            const struct registration *s=&report->shifts[k-1];
            int left=x+s->dx,top=y+s->dy;
            if (left<0 || left+STEP>w || top<0 || top+STEP>h) { stop=1; break; }
            input[k]=planes[k]+top*pitch+left;
        }
        uint32_t sum[STEP*STEP];
        for (unsigned k=1;!stop && k<n;++k) {
            uint32_t sad=0,peak=0,highest=0;
            for (int j=0;j<STEP;++j) for (int i=0;i<STEP;++i) {
                int t=j*STEP+i,off=j*pitch+i;
                unsigned a=input[0][off],b=input[k][off],diff=distance(a,b);
                sad+=diff;
                peak=peak>diff?peak:diff;
                highest=highest>a?highest:a;
                highest=highest>b?highest:b;
                sum[t]=(k==1?a:sum[t])+b;
            }
            if (highest>=clip) stop=3;
            else if (sad>2*STEP*STEP*sigma || peak>7*sigma) stop=2;
        }
        if (stop==1) ++report->edge;
        else if (stop==2) ++report->changed;
        else if (stop==3) ++report->clipped;
        else ++report->fused;
        for (int j=0;j<STEP;++j) {
            uint16_t *row=out+(y+j)*pitch+x;
            if (stop) memcpy(row,input[0]+j*pitch,STEP*2);
            else for (int i=0;i<STEP;++i)
                row[i]=(uint16_t)((sum[j*STEP+i]+n/2)/n);
        }
    }
    return 1;
}
