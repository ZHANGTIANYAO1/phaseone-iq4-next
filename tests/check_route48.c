/* Synchronous table double. No event loop, binary module or hardware. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include "route48.h"

static struct route48 route;
static struct iq47_binding bound;
static uint64_t generation;
static unsigned busy_bind,busy_dispatch,busy_retire,refresh_busy,not_settled;
static unsigned key_calls,photo,nr,retired,entries,inside,reenter,checks,opened;
static int native_key,context;

static void nested(void) {
    if(!reenter) return;
    reenter=0;
    struct t48_event e={.generation=generation,.seq=route.touch.seq+1,.ms=route.touch.ms,.kind=T48_IDLE};
    assert(route48_input(&route,&e,NULL)==SM_BUSY);
    assert(route48_idle(&route)==SM_BUSY);
    assert(route48_close(&route)==SM_BUSY);
    assert(route48_presented(&route,generation,e.seq)==SM_BUSY);
    checks++;
}
static void key(void *c,void *p) {
    assert(inside && c==&context && p==&native_key);
    key_calls++;
    nested();
}
static void activate(void *c,unsigned row) {
    assert(inside && c==&context);
    if(row==T48_PHOTO) photo++;
    else {assert(row==T48_NR);nr++;}
    nested();
}
static int settled(const void *c) {assert(c==&context);return !not_settled;}
static const struct route48_driver driver={&context,key,activate,settled};
static const struct fl_api api;
static int attach(const struct iq47_binding *b) {
    assert(!bound.live && b && b->live==&route.live && b->live->generation==generation);
    assert(b->live->owner==17 && b->api==&api && b->dispatch && b->settled);
    if(busy_bind) return SM_BUSY;
    bound=*b;
    opened++;
    return SM_OK;
}
static int refresh(struct iq48_result *r) {
    r->pending=refresh_busy || !bound.settled(bound.context);
    return r->refresh=r->pending?SM_BUSY:SM_OK;
}
static int deliver(uint64_t g,void *event,struct iq48_result *r) {
    assert(g==generation && bound.live && bound.live->generation==g && event && r && !inside);
    if(busy_dispatch) return SM_BUSY;
    entries++;
    inside=1;
    bound.dispatch(bound.context,event);
    inside=0;
    (void)refresh(r);
    return SM_OK;
}
static int idle(uint64_t g,struct iq48_result *r) {
    assert(g==generation && bound.live && bound.live->generation==g && r && !inside);
    return refresh(r);
}
static int retire(uint64_t g) {
    assert(g==generation && bound.live && !inside);
    if(busy_retire || bound.live->generation || bound.live->drawing || bound.live->outer_depth)
        return SM_BUSY;
    bound=(struct iq47_binding){0};
    retired++;
    return SM_OK;
}
static const struct iq48_ui table={IQ48_VERSION,sizeof table,sizeof bound,sizeof route.live,
                                   attach,deliver,idle,retire};
static uintptr_t invoke(uintptr_t op,uintptr_t p,uintptr_t n,uintptr_t a,uintptr_t b,
                        uintptr_t c,uintptr_t d,uintptr_t e) {
    struct iq48_query *q=(void *)p;
    assert(op==IQ48_GET_UI && q && n==sizeof *q && !(a|b|c|d|e));
    assert(q->abi==SM_ABI && q->generation==generation && q->bytes==n && !q->result);
    assert(q->version==IQ48_VERSION && q->table_bytes==sizeof table);
    q->result=&table;
    return SM_OK;
}
static const struct fl_api api={FL_MAGIC,FL_ABI,sizeof api,invoke};
static int start(void) {return route48_open(&route,&api,17,generation,&driver,5,400);}
static void fresh(void) {
    assert(!bound.live && !inside && !busy_dispatch && !busy_retire && !refresh_busy && !not_settled);
    route=(struct route48){0};
    generation++;
    assert(start()==SM_OK);
}
static struct t48_event event(unsigned kind,unsigned contacts,unsigned keys,unsigned hit) {
    return (struct t48_event){generation,route.touch.seq+1,route.touch.ms+1,kind,1,contacts,keys,hit,0,0};
}
static int input(struct t48_event e) {
    return route48_input(&route,&e,e.kind==T48_KEY?&native_key:NULL);
}
static void send(unsigned kind,unsigned contacts,unsigned keys,unsigned hit) {
    struct t48_event e=event(kind,contacts,keys,hit);
    assert(input(e)==SM_OK && route.touch.seq==e.seq);
}
static void ack(void) {
    uint64_t seq=route.touch.seq;
    assert(route.awaiting==seq && seq);
    assert(route48_presented(&route,generation+1,seq)==SM_GENERATION);
    assert(route48_presented(&route,generation,seq+1)==SM_OBSERVATION && route.awaiting==seq);
    route.live.drawing=1;
    assert(route48_presented(&route,generation,seq)==SM_BUSY);
    route.live.drawing=0;
    route.live.outer_depth=1;
    assert(route48_presented(&route,generation,seq)==SM_BUSY);
    route.live.outer_depth=0;
    assert(route48_presented(&route,generation,seq)==SM_OK && !route.awaiting);
    assert(route48_presented(&route,generation,seq)==SM_ALREADY);
}
static void lifecycle(void) {
    generation++;
    assert(route48_open(NULL,&api,17,generation,&driver,5,400)==SM_INVALID);
    not_settled=1;
    assert(start()==SM_BUSY && !route.ui && !bound.live);
    not_settled=0;
    busy_bind=1;
    assert(start()==SM_BUSY && !route.ui && !bound.live);
    busy_bind=0;
    assert(start()==SM_OK && start()==SM_BUSY);
    assert(route48_idle(&route)==SM_ALREADY);
    assert(route48_presented(&route,generation,1)==SM_ALREADY);
    struct t48_event e=event(T48_KEY,0,1,0);
    assert(route48_input(&route,&e,NULL)==SM_INVALID);
    e.generation++;
    assert(input(e)==SM_GENERATION && !route.touch.seq);
    e.generation--;
    busy_dispatch=1;
    assert(input(e)==SM_BUSY && !route.touch.seq && !key_calls);
    busy_dispatch=0;
    route.live.drawing=1;
    assert(input(e)==SM_BUSY && !route.touch.seq);
    route.live.drawing=0;
    reenter=1;
    assert(input(e)==SM_OK && input(e)==SM_ALREADY && key_calls==1 && checks==1);
    send(T48_KEY,0,1,0);
    send(T48_KEY,0,0,0);
    assert(key_calls==3);
    e=event(T48_DOWN,1,0,T48_PHOTO);
    assert(input(e)==SM_BUSY && route.touch.seq==3);
    ack();
    assert(input(e)==SM_OK && input(e)==SM_ALREADY);
    e=event(T48_UP,0,0,T48_PHOTO);
    e.ms=route.touch.start+400;
    e.x=-5;e.y=5;
    reenter=1;
    assert(input(e)==SM_OK && input(e)==SM_ALREADY && photo==1 && checks==2);
    assert(input(event(T48_KEY,0,1,0))==SM_BUSY);
    ack();
    send(T48_DOWN,1,0,T48_NR);
    send(T48_UP,0,0,T48_NR);
    assert(nr==1);
    ack();
    assert(route48_close(&route)==SM_OK && route.closed);
    assert(route48_close(&route)==SM_NOT_ATTACHED && start()==SM_BUSY);
}
static void cancels(void) {
    unsigned prev=photo;
    fresh();
    for(unsigned i=0;i<8;i++){
        send(T48_DOWN,1,0,T48_PHOTO);
        struct t48_event e=event(T48_MOVE,1,0,T48_PHOTO);
        switch(i) {
        case 0:e.x=6;break;
        case 1:e.kind=T48_SCROLL;break;
        case 2:e.kind=T48_CANCEL;break;
        case 3:e.kind=T48_DOWN;e.contacts=3;e.bit=2;break;
        case 4:e.kind=T48_KEY;e.keys=1;break;
        case 5:e.ms=route.touch.start+401;break;
        case 6:e.hit=T48_NR;break;
        default:e.x=INT32_MIN;e.y=INT32_MAX;break;
        }
        assert(input(e)==SM_OK);
        if(i==4)send(T48_KEY,1,0,0);
        if(i==3)send(T48_UP,1,0,0);
        send(T48_UP,0,0,T48_PHOTO);
        assert(photo==prev && nr==1);
        ack();
    }
    assert(route48_close(&route)==SM_OK);
}
static void deferred(void) {
    fresh();
    send(T48_DOWN,1,0,T48_NR);
    refresh_busy=1;
    struct t48_event e=event(T48_UP,0,0,T48_NR);
    assert(input(e)==SM_OK && input(e)==SM_ALREADY && route.state.pending);
    unsigned n=entries;
    assert(route48_idle(&route)==SM_BUSY);
    assert(input(event(T48_DOWN,1,0,T48_NR))==SM_BUSY);
    refresh_busy=0;
    route.live.outer_depth=1;
    assert(route48_idle(&route)==SM_BUSY);
    route.live.outer_depth=0;
    assert(route48_idle(&route)==SM_OK && route48_idle(&route)==SM_ALREADY);
    assert(nr==2 && n==entries);
    ack();
    assert(route48_close(&route)==SM_OK);
}
static void order(void) {
    for(unsigned i=0;i<4;i++) {
        fresh();
        send(T48_DOWN,1,0,T48_PHOTO);
        struct t48_event e=event(T48_UP,0,0,T48_PHOTO);
        if(i==0)e.seq++;
        if(i==1)e.ms=0;
        if(i==2)e.seq=0;
        if(i==3)e.kind=T48_IDLE+1;
        assert(input(e)==SM_OBSERVATION && route.closed);
        assert(input(e)==SM_NOT_ATTACHED && !bound.live);
    }
}
static void exits(void) {
    for(unsigned i=0;i<3;i++) {
        fresh();
        send(T48_DOWN,1,0,T48_PHOTO);
        struct t48_event e=event(i==0?T48_BACK:i==1?T48_LEAVE:T48_CANCEL,0,0,0);
        if(i==2)e.seq++;
        busy_retire=1;
        assert(input(e)==SM_BUSY && bound.live);
        busy_retire=0;
        unsigned count=entries;
        struct t48_event other=e;
        other.seq++;
        assert(input(other)==SM_BUSY);
        other=e;other.generation++;
        assert(input(other)==SM_BUSY);
        other=e;other.kind=T48_UP;
        assert(input(other)==SM_BUSY);
        assert(route48_idle(&route)==SM_BUSY && route48_presented(&route,generation,1)==SM_BUSY);
        assert(start()==SM_BUSY && entries==count && bound.live);
        int rc=input(e);
        printf("exit_retry=%u result=%d\n",i,rc);
        assert(rc==(i==2?SM_OBSERVATION:SM_OK) && route.closed && !bound.live);
    }
}
static void direct_close(void) {
    fresh();
    send(T48_KEY,0,0,0);
    assert(route.awaiting);
    struct t48_event back=event(T48_BACK,0,0,0);
    route.live.drawing=1;
    assert(input(back)==SM_BUSY);
    route.live.drawing=0;
    assert(input(event(T48_DOWN,1,0,T48_NR))==SM_BUSY);
    assert(route48_presented(&route,generation,1)==SM_BUSY);
    busy_retire=1;
    assert(route48_close(&route)==SM_BUSY && bound.live);
    busy_retire=0;
    assert(route48_close(&route)==SM_OK && !bound.live);
    assert(input(back)==SM_NOT_ATTACHED);
    fresh();
    send(T48_KEY,0,0,0);
    assert(route.awaiting);
    assert(input(event(T48_LEAVE,0,0,0))==SM_OK && !bound.live);
}
int main(void) {
    lifecycle();
    cancels();
    deferred();
    order();
    exits();
    direct_close();
    assert(opened==retired && photo==1 && nr==2);
    printf("sessions=%u events=%u nested=%u key=%u photo=%u nr=%u\n",
           opened,entries,checks,key_calls,photo,nr);
    return 0;
}
