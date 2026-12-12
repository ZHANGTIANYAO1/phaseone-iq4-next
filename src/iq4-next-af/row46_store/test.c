#define _POSIX_C_SOURCE 200809L
#include "row46.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#ifdef NDEBUG
#error assertions required
#endif
static struct row46 r;
static struct nr45 *n;
static unsigned requests,withdrawals,reentry;
static int probe;
static int request(struct nr45 *s,int on){
    requests++;
    if(probe){
        assert(r.busy && s==n);
        assert(row46_set(&r,!on)==IQ4_SETTINGS_BUSY);
        assert(row46_snapshot(&r).epoch);
        if(!on || !nr45_snapshot(s).requested)
            assert(!nr45_snapshot(s).ready && !nr45_snapshot(s).admitted);
        reentry++;
    }
    return nr45_request(s,on);
}
static int ready(struct nr45 *s,int on){
    if(probe){
        assert(r.busy && !on && row46_set(&r,1)==IQ4_SETTINGS_BUSY);
        withdrawals++;reentry++;
    }
    return nr45_ready(s,on);
}
static const struct guard45_api api={
    request,ready,nr45_snapshot,nr45_latch,nr45_allowed,nr45_tile
};
static int set(int on){
    probe=1;
    int rc=row46_set(&r,on);
    assert(!r.busy);
    probe=0;
    return rc;
}
static void saved(const char *path,const char *want){
    char data[8];
    FILE *f=fopen(path,"rb");
    assert(f && fread(data,1,sizeof data,f)==strlen(want) && !memcmp(data,want,strlen(want)) && !fclose(f));
}
static void open_row(const char *mode,const char *state,int configurable){
    assert(!nr45_open(&n,mode,state,configurable));
    assert(!row46_init(&r,&api,n));
    assert(!row46_snapshot(&r).ready && !row46_snapshot(&r).admitted);
}
static void close_row(void){
    r=(struct row46){0};
    nr45_close(n);n=NULL;
}
int main(int argc,char **argv){
    assert(argc==4);
    const char *mode=argv[1],*state=argv[2],*path=argv[3];
    assert(row46_init(NULL,&api,NULL)==FP_INVALID);
    assert(!row46_snapshot(NULL).epoch && row46_set(NULL,0)==FP_INVALID);
    assert(row46_init(&r,&api,NULL)==FP_INVALID && !r.store);
    assert(!nr45_open(&n,mode,state,1));
    assert(row46_init(&r,NULL,n)==FP_INVALID);
    for(unsigned i=0;i<6;i++){
        struct guard45_api a=api;
        switch(i){
        case 0:a.request=NULL;break;case 1:a.ready=NULL;break;case 2:a.snapshot=NULL;break;
        case 3:a.latch=NULL;break;case 4:a.allowed=NULL;break;case 5:a.tile=NULL;break;
        }
        assert(row46_init(&r,&a,n)==FP_INVALID && !r.store && !r.api);
        assert(!row46_snapshot(&r).configurable && set(0)==FP_INVALID);
    }
    assert(!row46_init(&r,&api,n) && row46_snapshot(&r).configurable);
    assert(set(-1)==FP_INVALID && set(2)==FP_INVALID && !requests && !withdrawals);
    assert(!set(0) && access(path,F_OK));
    assert(guard45_arm(&api,n,1)==FP_UNAVAILABLE);
#ifdef FP_FILE_TESTING
    for(unsigned i=1;i<=4;i++){
        nr45_fail_once(n,i);
        assert(set(1)==FP_INVALID && access(path,F_OK));
        assert(row46_snapshot(&r).save_failed && !row46_snapshot(&r).admitted);
        assert(set(0)==FP_INVALID && row46_snapshot(&r).save_failed);
    }
#endif
    /* Explicit unauthorised ready on OFF simulates a stale upstream flag. */
    assert(!nr45_ready(n,1) && !set(1));
    assert(!row46_snapshot(&r).ready && !row46_snapshot(&r).admitted);
    saved(path,"on\n");
    assert(guard45_arm(&api,n,0)==FP_UNAVAILABLE && !guard45_arm(&api,n,1));
    struct nr45_capture first=nr45_latch(n,42);
    assert(!set(1) && nr45_allowed(n,first,42)==32);
    assert(!set(0) && !nr45_allowed(n,first,42));
    saved(path,"off\n");
    assert(!set(1) && !row46_snapshot(&r).admitted);
    close_row();
    open_row(mode,state,1);
    assert(row46_snapshot(&r).requested==32 && !nr45_allowed(n,first,42));
    assert(!guard45_arm(&api,n,1) && !nr45_allowed(n,first,42));
#ifdef FP_FILE_TESTING
    for(unsigned i=1;i<=4;i++){
        struct nr45_capture old=nr45_latch(n,42);
        assert(old.epoch);
        nr45_fail_once(n,i);
        assert(set(0)==FP_INVALID);
        struct nr45_view v=row46_snapshot(&r);
        assert(v.requested==32 && !v.ready && !v.admitted && v.save_failed && v.configurable);
        assert(!nr45_allowed(n,old,42));
        saved(path,"on\n");
        assert(set(1)==FP_INVALID && row46_snapshot(&r).save_failed);
        assert(guard45_arm(&api,n,1)==FP_UNAVAILABLE);
        assert(!set(0) && !row46_snapshot(&r).save_failed && !row46_snapshot(&r).requested);
        saved(path,"off\n");
        assert(!set(1) && !guard45_arm(&api,n,1) && !nr45_allowed(n,old,42));
    }
    nr45_fail_once(n,5);
    assert(!set(0) && row46_snapshot(&r).sync_warning && !row46_snapshot(&r).requested);
    assert(!set(0) && row46_snapshot(&r).sync_warning);
    nr45_fail_once(n,5);
    assert(!set(1) && row46_snapshot(&r).sync_warning && !row46_snapshot(&r).admitted);
    assert(guard45_arm(&api,n,1)==FP_UNAVAILABLE);
    assert(!set(0) && !set(1) && !row46_snapshot(&r).sync_warning);
    assert(!guard45_arm(&api,n,1));
    nr45_fail_once(n,4);
    assert(set(0)==FP_INVALID && !row46_snapshot(&r).admitted);
    close_row();open_row(mode,state,1);
    assert(row46_snapshot(&r).requested==32 && !row46_snapshot(&r).save_failed);
    assert(!set(0) && !set(1));
    puts("injected_enable=4 injected_disable=4 failed_close_reopened=1 retry_ok=4 sync_warn=2");
#endif
    close_row();open_row(mode,state,0);
    assert(!row46_snapshot(&r).configurable && row46_snapshot(&r).requested==32);
    assert(set(0)==FP_UNAVAILABLE && set(1)==FP_UNAVAILABLE);
    close_row();open_row(mode,state,1);
    assert(!set(0));saved(path,"off\n");
    close_row();open_row(mode,state,1);
    assert(!row46_snapshot(&r).requested);
    assert(!set(1) && !guard45_arm(&api,n,1));
    FILE *file=fopen(path,"wb");
    assert(file && fputs("bad\n",file)>=0 && !fclose(file));
    assert(set(0)==FP_INVALID);
    assert(!row46_snapshot(&r).admitted && row46_snapshot(&r).read_errors);
    close_row();open_row(mode,state,1);
    assert(!row46_snapshot(&r).configurable && set(0)==FP_UNAVAILABLE);
    saved(path,"bad\n");
    close_row();
    printf("row_bytes=%zu reentry_rejected=%u withdrawals=%u no_arm_by_connector=1\n",sizeof r,reentry,withdrawals);
}
