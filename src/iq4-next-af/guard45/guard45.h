#ifndef IQ4_NR45_GUARD_H
#define IQ4_NR45_GUARD_H

#include "tile45.h"

/* Zero-initialize a single guard for one serialized capture stream. Keep it
 * alive across frames. Pass a complete, immutable API of the same module. */
struct guard45_api {
    __typeof__(&nr45_request) request;
    __typeof__(&nr45_ready) ready;
    __typeof__(&nr45_snapshot) snapshot;
    __typeof__(&nr45_latch) latch;
    __typeof__(&nr45_allowed) allowed;
    __typeof__(&nr45_tile) tile;
};
enum { GUARD45_LIMIT = 1024 };
struct guard45 {
    const struct guard45_api *api;
    struct nr45 *store;
    uint64_t last_id;
    struct nr45_capture capture;
    unsigned count,done;
    uint64_t seen[GUARD45_LIMIT/64];
};
_Static_assert(sizeof(struct guard45)<=176,"bounded frame metadata on LP64");

/* Settings owner only. Withdraw first even if the subsequent save fails.
 * A failed save is still an error. Report it and retry the save explicitly. */
static inline int guard45_off(const struct guard45_api *a,struct nr45 *n){
    if(!a || !n || !a->ready || !a->request)return FP_INVALID;
    int rc=a->ready(n,0);
    return rc?rc:a->request(n,0);
}

/* Re-arm only after independent calibration validation and a current preference
 * check. Storage is read here on a settings transition, never per tile. */
static inline int guard45_arm(const struct guard45_api *a,struct nr45 *n,int calibrated){
    if(!a || !n || !a->ready || !a->request || !a->snapshot)return FP_INVALID;
    int rc=a->ready(n,0);
    if(rc)return rc;
    if(calibrated!=1)return FP_UNAVAILABLE;
    struct nr45_view v=a->snapshot(n);
    if(v.requested!=IQ4D_NR || !v.configurable || v.save_failed || v.sync_warning ||
       v.read_errors)return FP_UNAVAILABLE;
    rc=a->request(n,1);
    return rc?rc:a->ready(n,1);
}

static inline int guard45_abort(struct guard45 *g,int error){
    if(g)g->count=0;
    return error;
}

/* IDs increase strictly. A rejected or skipped frame cannot be restarted. */
static inline int guard45_begin(struct guard45 *g,const struct guard45_api *a,
                                struct nr45 *n,uint64_t id,unsigned count){
    if(!g || id<=g->last_id)return guard45_abort(g,FP_INVALID);
    g->last_id=id;
    if(g->count || !a || !n || !a->latch || !a->allowed || !a->tile ||
       !count || count>GUARD45_LIMIT)return guard45_abort(g,FP_INVALID);
    g->capture=a->latch(n,id);
    if(!g->capture.epoch)return 0;
    if(g->capture.id!=id)return FP_INVALID;
    g->api=a; g->store=n; g->count=count; g->done=0;
    for(unsigned i=0;i<(count+63)/64;i++)g->seen[i]=0;
    return IQ4D_NR;
}

/* Index is the stable row-major spatial ID, independent of buffer address or
 * scheduling order. Destination is private, prefilled and uncommitted. */
static inline int guard45_tile(struct guard45 *g,uint64_t id,unsigned index,
        const uint16_t *raw,uint16_t *dst,float black,float var,float shot,unsigned white){
    if(!g || id!=g->last_id || index>=g->count)return guard45_abort(g,FP_INVALID);
    uint64_t mask=UINT64_C(1)<<(index&63);
    uint64_t *word=&g->seen[index>>6];
    if(*word&mask)return guard45_abort(g,FP_INVALID);
    *word|=mask;
    int rc=g->api->tile(g->store,g->capture,id,raw,dst,black,var,shot,white);
    if(rc!=IQ4D_NR)return guard45_abort(g,rc<0?rc:FP_UNAVAILABLE);
    ++g->done;
    return IQ4D_NR;
}

/* Only IQ4D_NR here authorizes one publication. Call under the same owner
 * serialization as the publish operation and settings changes. If any step
 * fails, discard every staged tile and retain the original, never publish a mix. */
static inline int guard45_finish(struct guard45 *g,uint64_t id){
    if(!g || id!=g->last_id || !g->count || g->done!=g->count)
        return guard45_abort(g,FP_INVALID);
    g->count=0;
    return g->api->allowed(g->store,g->capture,id)==IQ4D_NR ? IQ4D_NR:FP_UNAVAILABLE;
}
#endif
