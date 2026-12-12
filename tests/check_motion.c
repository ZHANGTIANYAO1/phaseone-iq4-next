#include "iq4-next-af/preview_eis/bridge.h"
#include "iq4-next-af/burst/fuse.h"
#include "iq4-photo-tile-aarch64-01/tile.h"
#include "iq4-eis-motion/motion.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(c) do { if (!(c)) { fprintf(stderr,"check failed at line %d: %s\n",__LINE__,#c); return 1; } } while (0)

static int preview_test(void) {
    enum { W=1024, H=764, N=W*H*3 };
    static uint8_t src[N],shifted[N],expected[N],dst[N];
    for (size_t i=0;i<N;i++) src[i]=(uint8_t)(1+i%251);
    for (int y=0;y<H-23;y++)
        memcpy(shifted+y*W*3+31*3,src+(y+23)*W*3,(W-31)*3);
    CHECK(!iq4_preview_rgb(src,expected,0,0,2*N));
    CHECK(!iq4_preview_rgb(shifted,dst,31,-23,2*N));
    CHECK(!memcmp(expected,dst,N) && !memchr(dst,0,N));
    CHECK(iq4_preview_rgb(src,dst,32,0,2*N)<0);
    CHECK(iq4_preview_rgb(src,dst,0,0,1)<0 && !memcmp(expected,dst,N));
    double q[4]={1,0,0,0},rate[3]={0,0,1};
    CHECK(!em_integrate_body_rate(q,rate,0.01));
    CHECK(fabs(q[3]-sin(0.005))<1e-12);
    return 0;
}

static int burst_test(void) {
    enum { W=64, N=W*W };
    uint16_t data[4][N],out[N];
    const uint16_t *planes[]={data[0],data[1],data[2],data[3]};
    struct counts report;
    uint32_t state=19;
    for (int i=0;i<N;i++) {
        state=1664525u*state+1013904223u;
        for (int k=0;k<4;k++) data[k][i]=(uint16_t)(1000+(state>>18)+2*k);
    }
    for (unsigned n=2;n<=4;n++) {
        CHECK(iq4_trial_fuse(planes,n,out,W,W,W,8,65535,1,&report)==1);
        CHECK(report.fused==64);
        for (int i=0;i<N;i++) CHECK(out[i]==data[0][i]+n-1);
    }
    data[1][0]=65535;
    CHECK(iq4_trial_fuse(planes,2,out,W,W,W,8,65535,1,&report)==1);
    CHECK(report.clipped==1 && out[0]==data[0][0]);
    CHECK(!iq4_trial_fuse(planes,4,out,W,W,W,8,65535,0,&report));
    CHECK(!memcmp(out,data[0],sizeof out));
    CHECK(iq4_trial_fuse(planes,4,data[0],W,W,W,8,65535,1,&report)<0);
    return 0;
}

static int fft_test(void) {
    static uint8_t mosaic[IQ4_PT_RAW_BYTES];
    size_t bytes=iq4_pt_workspace_bytes(),align=iq4_pt_workspace_alignment();
    void *storage=malloc(bytes+align);
    CHECK(storage);
    void *work=(void *)(((uintptr_t)storage+align-1)&~(uintptr_t)(align-1));
    iq4_pt_tap taps[2]={{0,0,1},{0,1,0}};
    iq4_pt_request r={mosaic,sizeof mosaic,1024,0,0,1,taps,2};
    iq4_pt_result v={0};
    CHECK(iq4_pt_run(&r,work,bytes-1,&v)==IQ4_PT_FAULT);
    CHECK(iq4_pt_run(&r,work,bytes,&v)==IQ4_PT_PASSTHROUGH && v.reason==IQ4_PT_IDENTITY);
    r.tap_count=2;taps[0].weight=0.75;taps[1].weight=0.25;
    CHECK(iq4_pt_run(&r,work,bytes,&v)==IQ4_PT_PASSTHROUGH && v.reason==IQ4_PT_WEAK_TEXTURE);
    for (unsigned i=0;i<sizeof mosaic/2;i++) mosaic[2*i+1]=(i&16)?80:20;
    CHECK(iq4_pt_run(&r,work,bytes,&v)==IQ4_PT_READY);
    CHECK(v.data && v.bytes==sizeof mosaic && memcmp(v.data,mosaic,sizeof mosaic));
    CHECK(v.texture_snr>=16 && isfinite(v.peak_gain));
    free(storage);
    return 0;
}

int main(int argc,char **argv) {
    if (argc!=2) return 2;
    if (!strcmp(argv[1],"preview")) return preview_test();
    if (!strcmp(argv[1],"burst")) return burst_test();
    if (!strcmp(argv[1],"fft")) return fft_test();
    return 2;
}
