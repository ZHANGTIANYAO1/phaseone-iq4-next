#include "../guard45/guard45.h"
#include <assert.h>
#include <stdio.h>
int main(int argc,char **argv){
    const struct guard45_api a={nr45_request,nr45_ready,nr45_snapshot,nr45_latch,nr45_allowed,nr45_tile};
    struct nr45 *n=NULL;
    assert(argc==4 && !nr45_open(&n,argv[1],argv[2],1));
    assert(!nr45_request(n,1) && !guard45_arm(&a,n,1));
    struct nr45_capture old=nr45_latch(n,1);
    nr45_fail_once(n,4);
    assert(guard45_off(&a,n)==FP_INVALID && !nr45_snapshot(n).admitted);
    assert(guard45_arm(&a,n,1)==FP_UNAVAILABLE);
    nr45_close(n);
    assert(!nr45_open(&n,argv[1],argv[2],1));
    struct nr45_view after=nr45_snapshot(n);
    assert(after.requested==32 && !after.ready && !after.save_failed && !after.admitted);
    assert(!guard45_arm(&a,n,1) && nr45_snapshot(n).admitted==32);
    assert(!nr45_allowed(n,old,1));
    assert(!guard45_off(&a,n));
    nr45_close(n);
    puts("failed_off_reopen_requested=32 initial_admitted=0 explicit_arm_admitted=32 old_token=0");
}
