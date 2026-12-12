/* The kernel defines its result layout privately. Compile it exactly once here. */
#include "raw_meter/meter.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { STRIDE=526, W=513, H=509, WORDS=STRIDE*(H+1), TRIALS=31 };
static uint16_t raw[WORDS];
static uint32_t histogram[4*65536], oracle[4*65536];
static result expected[4], output[4];

static void reference(void) {
    const uint16_t edge[]={0,1024,1669,1670,64886,64887,65531,65532,65535};
    uint32_t seed=4711;
    for (unsigned y=1;y<=H;y++) for (unsigned x=3;x<W+3;x++) {
        seed=seed*1664525u+1013904223u;
        unsigned value=x<12 ? edge[x-3] : seed>>16;
        raw[y*STRIDE+x]=(uint16_t)value;
        unsigned p=(y%2)*2+x%2;
        oracle[p*65536+value]++;
        result *r=expected+p;
        r->n++; r->sum+=value;
        r->low+=value<=1669;
        r->high+=value>=64887;
        r->white+=value>=65532;
        if (value>r->peak) r->peak=value;
    }
    for (unsigned p=0;p<4;p++) {
        result *r=expected+p;
        for (unsigned k=0,d=100;k<4;k++,d*=10) {
            uint64_t rank=(r->n*(d-1)+d-1)/d, cum=0;
            for (unsigned v=0;v<65536;v++) {
                cum+=oracle[p*65536+v];
                if (cum>=rank) { r->q[k]=v; break; }
            }
        }
    }
}

static int run(unsigned mode) {
    return meter(raw,WORDS,STRIDE,3,1,W,H,mode,mode==2?NULL:histogram,
                 mode==2?0:4*65536,output,4);
}
static int cmp(const void *a,const void *b) {
    double x=*(const double *)a,y=*(const double *)b;
    return (x>y)-(x<y);
}
int main(void) {
    reference();
    for (unsigned mode=0;mode<3;mode++) {
        if (run(mode)) return 1;
        if (mode<2 && memcmp(histogram,oracle,sizeof oracle)) return 1;
        for (unsigned p=0;p<4;p++) {
            result want=expected[p];
            if (mode==2) memset(want.q,0,sizeof want.q);
            if (memcmp(output+p,&want,sizeof want)) {
                fprintf(stderr,"meter mismatch mode=%u phase=%u\n",mode,p);
                return 1;
            }
            if (mode==0)
                printf("phase=%u n=%llu low=%llu high=%llu white=%llu p99=%llu peak=%llu\n",
                       p,(unsigned long long)want.n,(unsigned long long)want.low,
                       (unsigned long long)want.high,(unsigned long long)want.white,
                       (unsigned long long)want.q[0],(unsigned long long)want.peak);
        }
    }
    if (meter(raw,H*STRIDE+W+2,STRIDE,3,1,W,H,2,NULL,0,output,4)!=-1) return 1;
    double ms[3][TRIALS];
    for (unsigned i=0;i<TRIALS;i++) for (unsigned j=0;j<3;j++) {
        unsigned mode=(i+j)%3;
        clock_t start=clock();
        if (run(mode)) return 1;
        clock_t end=clock();
        if (start==(clock_t)-1 || end==(clock_t)-1) return 1;
        ms[mode][i]=1000.0*(end-start)/CLOCKS_PER_SEC;
    }
    const char *names[]={"phase","raster","neon_counts_only"};
    for (unsigned i=0;i<3;i++) {
        qsort(ms[i],TRIALS,sizeof(double),cmp);
        printf("synthetic %dx%d %s CPU ms p50=%.3f p95=%.3f n=%d\n",
               W,H,names[i],ms[i][15],ms[i][29],TRIALS);
    }
    return 0;
}
