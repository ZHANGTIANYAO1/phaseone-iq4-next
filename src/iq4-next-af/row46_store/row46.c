#include "row46.h"

static int complete46(const struct guard45_api *a){
    return a && a->request && a->ready && a->snapshot && a->latch &&
           a->allowed && a->tile;
}
int row46_init(struct row46 *r,const struct guard45_api *a,struct nr45 *n){
    if(!r)return FP_INVALID;
    *r=(struct row46){0};
    if(!complete46(a) || !n)return FP_INVALID;
    r->api=a;
    r->store=n;
    return FP_OK;
}
struct nr45_view row46_snapshot(const struct row46 *r){
    if(!r || !r->store || !complete46(r->api))return (struct nr45_view){0};
    return r->api->snapshot(r->store);
}
int row46_set(struct row46 *r,int enabled){
    if(!r || !r->store || !complete46(r->api) || (enabled!=0 && enabled!=1))
        return FP_INVALID;
    if(r->busy)return IQ4_SETTINGS_BUSY;
    r->busy=1;
    const struct guard45_api *a=r->api;
    struct nr45 *n=r->store;
    int rc;
    if(!enabled){
        /* The saved ON value remains visible on failure, so a second OFF
         * retries the actual write. Never restore readiness here. */
        rc=guard45_off(a,n);
    }else{
        struct nr45_view before=a->snapshot(n);
        /* A stale ready bit on an OFF preference must not arm a new ON.
         * A repeated ON of an already armed preference is non-destructive. */
        rc=before.requested==IQ4D_NR ? FP_OK : a->ready(n,0);
        if(!rc)rc=a->request(n,1);
    }
    if(!rc){
        struct nr45_view after=a->snapshot(n);
        if(after.save_failed || after.read_errors ||
           after.requested!=(enabled?IQ4D_NR:0u) ||
           (!enabled && (after.ready || after.admitted)))rc=FP_INVALID;
    }
    r->busy=0;
    return rc;
}
