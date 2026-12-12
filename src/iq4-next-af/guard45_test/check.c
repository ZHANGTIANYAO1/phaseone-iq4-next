#define _POSIX_C_SOURCE 200809L
#include "../guard45/guard45.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#ifdef NDEBUG
#error assertions required
#endif
#define iq4u_denoise real_kernel
#include "../../iq4-unified/noise/detail.c"
#undef iq4u_denoise
static struct nr45 *n;
static unsigned action,kernels,stubs;
static uint16_t raw[512*512],dst[512*512],saved[512*512];
static const unsigned center=256*512+256;
static const struct guard45_api api={
    nr45_request,nr45_ready,nr45_snapshot,nr45_latch,nr45_allowed,nr45_tile
};
int iq4u_denoise(const uint16_t *a,uint16_t *b,float black,float var,float shot,unsigned white){
    ++kernels;
    int rc=real_kernel(a,b,black,var,shot,white);
    if(action==1)assert(!guard45_arm(&api,n,1));
    if(action==2){
        assert(!guard45_off(&api,n));
        assert(!nr45_request(n,1) && !guard45_arm(&api,n,1));
    }
    return rc;
}
static int stage(struct guard45 *g,uint64_t id,unsigned index){
    return guard45_tile(g,id,index,raw,dst,1024,64,0,65532);
}
static void reset(void){memcpy(dst,raw,sizeof raw);}
static void numeric(void){
    struct guard45 g={0};
    assert(!guard45_begin(&g,&api,n,1,1) && guard45_finish(&g,1)==FP_INVALID);
    assert(guard45_arm(&api,n,1)==FP_UNAVAILABLE);
    assert(!nr45_request(n,1) && !guard45_arm(&api,n,1));
    assert(guard45_begin(&g,&api,n,1,1)==FP_INVALID);
    assert(guard45_begin(&g,&api,n,2,1)==32);
    reset();
    assert(stage(&g,2,0)==32 && dst[center]==2015);
    assert(stage(&g,2,0)==FP_INVALID && dst[center]==2015 && kernels==1);
    assert(guard45_finish(&g,2)==FP_INVALID);
    assert(guard45_begin(&g,&api,n,3,2)==32);
    reset();assert(stage(&g,3,1)==32 && guard45_finish(&g,3)==FP_INVALID);
    assert(stage(&g,3,0)==FP_INVALID);
    assert(guard45_begin(&g,&api,n,4,1)==32 && stage(&g,3,0)==FP_INVALID);
    assert(!g.count && guard45_finish(&g,4)==FP_INVALID);
    assert(guard45_begin(&g,&api,n,5,1)==32);
    reset();assert(stage(&g,5,0)==32 && guard45_finish(&g,5)==32);
    assert(guard45_finish(&g,5)==FP_INVALID && guard45_begin(&g,&api,n,5,1)==FP_INVALID);
    assert(guard45_begin(&g,&api,n,6,1)==32);
    reset();assert(stage(&g,6,0)==32 && !guard45_off(&api,n));
    assert(!nr45_request(n,1) && !guard45_arm(&api,n,1));
    assert(guard45_finish(&g,6)==FP_UNAVAILABLE);
    for(action=1;action<=2;action++){
        unsigned id=6+action;
        assert(guard45_begin(&g,&api,n,id,1)==32);
        reset();assert(stage(&g,id,0)==FP_UNAVAILABLE && dst[center]==2015);
        assert(guard45_finish(&g,id)==FP_INVALID && !g.count);
    }
    action=0;
    assert(guard45_begin(&g,&api,n,9,1)==32);
    assert(guard45_arm(&api,n,0)==FP_UNAVAILABLE && !nr45_snapshot(n).admitted);
    reset();assert(stage(&g,9,0)==FP_UNAVAILABLE && !memcmp(dst,raw,sizeof raw));
    assert(guard45_arm(&api,n,2)==FP_UNAVAILABLE && !guard45_arm(&api,n,1));
    const float invalid[]={0,-1,NAN,INFINITY,1e-8f,16777218.f};
    for(unsigned i=0;i<6;i++){
        unsigned id=10+i;
        assert(guard45_begin(&g,&api,n,id,1)==32);
        assert(guard45_tile(&g,id,0,raw,dst,1024,invalid[i],0,65532)==FP_INVALID);
        assert(!memcmp(dst,raw,sizeof raw) && guard45_finish(&g,id)==FP_INVALID);
    }
    assert(guard45_begin(&g,&api,n,16,1)==32);
    assert(guard45_tile(&g,16,0,raw,raw,1024,64,0,65532)==FP_INVALID);
    assert(!memcmp(raw,saved,sizeof raw));
    printf("real_kernel_calls=%u duplicate_center=2015 mid_tile_discard=2 invalid_variance=6 stale_finish_rejected=1\n",kernels);
}
static void persistence(const char *mode,const char *state,const char *path){
    for(unsigned fault=1;fault<=4;fault++){
        struct nr45_capture prior=nr45_latch(n,42);
        assert(prior.epoch);
        nr45_fail_once(n,fault);
        assert(guard45_off(&api,n)==FP_INVALID);
        struct nr45_view v=nr45_snapshot(n);
        assert(!v.ready && !v.admitted && v.requested==32 && v.save_failed);
        assert(!nr45_allowed(n,prior,42) && guard45_arm(&api,n,1)==FP_UNAVAILABLE);
        assert(!guard45_off(&api,n) && !nr45_snapshot(n).requested);
        assert(!nr45_request(n,1) && !guard45_arm(&api,n,1));
    }
    nr45_fail_once(n,5);
    assert(!guard45_off(&api,n) && nr45_snapshot(n).sync_warning && !nr45_snapshot(n).admitted);
    nr45_fail_once(n,5);
    assert(!nr45_request(n,1) && nr45_snapshot(n).sync_warning);
    assert(guard45_arm(&api,n,1)==FP_UNAVAILABLE && !nr45_snapshot(n).admitted);
    assert(!guard45_off(&api,n) && !nr45_request(n,1) && !guard45_arm(&api,n,1));
    for(unsigned i=0;i<3;i++){
        if(i==0)assert(!unlink(path));
        else{
            FILE *f=fopen(path,"wb");assert(f && fputs(i==1?"off\n":"bad\n",f)>=0 && !fclose(f));
        }
        assert(guard45_arm(&api,n,1)==FP_INVALID && !nr45_snapshot(n).admitted);
        assert(nr45_snapshot(n).read_errors && guard45_arm(&api,n,1)==FP_UNAVAILABLE);
        nr45_close(n);
        assert(!nr45_open(&n,mode,state,1) && !nr45_snapshot(n).admitted);
        if(i<2)assert(!nr45_request(n,1) && !guard45_arm(&api,n,1));
        else assert(nr45_snapshot(n).read_errors && guard45_arm(&api,n,1)==FP_UNAVAILABLE);
    }
    nr45_close(n);
    assert(!unlink(path) && !nr45_open(&n,mode,state,1));
    assert(!nr45_request(n,1) && !guard45_arm(&api,n,1));
    puts("failed_disable_revoked=4 sync_warning_blocked=1 external_rechecks=3");
}
static int stub(const struct nr45 *owner,struct nr45_capture c,uint64_t id,
                const uint16_t *a,uint16_t *b,float black,float var,float shot,unsigned white){
    (void)a;(void)b;(void)black;(void)var;(void)shot;(void)white;
    ++stubs;
    return nr45_allowed(owner,c,id);
}
static void boundaries(void){
    const struct guard45_api mock={nr45_request,nr45_ready,nr45_snapshot,nr45_latch,nr45_allowed,stub};
    struct guard45 g={0};
    uint64_t id=0;
    unsigned frames=0;
    const unsigned sizes[]={1,63,64,65,638,1023,1024};
    for(unsigned i=0;i<7;i++){
        unsigned count=sizes[i];
        for(unsigned r=0;r<16;r++){
            assert(guard45_begin(&g,&mock,n,++id,count)==32);
            for(unsigned j=0;j<count;j++)assert(stage(&g,id,(count-1-j+r)%count)==32);
            assert(g.done==count && guard45_finish(&g,id)==32 && guard45_finish(&g,id)==FP_INVALID);
            ++frames;
        }
        assert(guard45_begin(&g,&mock,n,++id,count)==32);
        assert(stage(&g,id,count)==FP_INVALID && !g.count);
        assert(guard45_begin(&g,&mock,n,++id,count)==32);
        for(unsigned j=0;j+1<count;j++)assert(stage(&g,id,j)==32);
        assert(guard45_finish(&g,id)==FP_INVALID);
        assert(guard45_begin(&g,&mock,n,++id,count)==32);
        assert(stage(&g,id,count-1)==32 && stage(&g,id,count-1)==FP_INVALID);
    }
    assert(guard45_begin(&g,&mock,n,++id,1025)==FP_INVALID);
    assert(guard45_begin(&g,&mock,n,++id,0)==FP_INVALID);
    assert(guard45_begin(&g,&mock,n,UINT64_MAX,1)==32 && stage(&g,UINT64_MAX,0)==32);
    assert(guard45_finish(&g,UINT64_MAX)==32 && guard45_begin(&g,&mock,n,0,1)==FP_INVALID);
    printf("stub_valid_frames=%u stub_calls=%u limit=%d guard_bytes=%zu\n",frames,stubs,GUARD45_LIMIT,sizeof g);
}
int main(int argc,char **argv){
    assert(argc==4 && !nr45_open(&n,argv[1],argv[2],1));
    for(unsigned i=0;i<512*512;i++)raw[i]=2000;
    raw[center]=2020;memcpy(saved,raw,sizeof raw);
    numeric();persistence(argv[1],argv[2],argv[3]);boundaries();
    nr45_close(n);
    assert(!memcmp(raw,saved,sizeof raw));
}
