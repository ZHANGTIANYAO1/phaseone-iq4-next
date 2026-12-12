/* Synchronous table double. No event loop, binary module or hardware. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include "input49.h"

static struct i49_queue q;
static struct iq47_binding bound;
static uint64_t generation;
static unsigned change_owner_on_bind,busy_bind,busy_dispatch,busy_retire,refresh_busy,not_settled;
static unsigned key_calls,photo,nr,retired,entries,inside,reenter,checks,opened;
static int context,refresh_result,receipt_mode,nested_owner,nested_rc;
static uint64_t who=17;
static unsigned level,timers,frames;
static struct i49_event event(unsigned kind,unsigned contacts,unsigned keys){
    return (struct i49_event){{generation,q.accepted+1,q.accepted+1,kind,1,contacts,keys,T48_PHOTO,0,0},0};
}
static void nested(void) {
    if(!reenter) return;
    reenter=0;
    struct i49_event e=event(T48_IDLE,0,0);
    assert(i49_post(&q,&e)==SM_BUSY);
    assert(i49_step(&q,generation)==SM_BUSY);
    assert(i49_frame(&q,generation)==SM_BUSY);
    assert(i49_clear(&q,generation)==SM_BUSY);
    assert(i49_close(&q,generation,1,1)==SM_BUSY);
    checks++;
}
static void key(void *c,void *p) {
    const struct i49_event *ev=p;
    assert(inside && c==&context && ev && ev->value.kind==T48_KEY);
    assert(ev->value.seq==q.consumed+1 && ev->value.generation==generation);
    assert(ev->timer?(level && ev->value.keys==level):ev->value.keys!=level);
    timers+=ev->timer;
    level=ev->value.keys;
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
static uint64_t owner(const void *c){
    assert(c==&context);
    if(nested_owner){nested_owner=0;nested_rc=i49_step(&q,generation);}
    return who;
}
static int present(void *c,uint64_t g,uint64_t seq,struct i49_receipt *r){
    assert(c==&context && g==generation && q.route.live.drawing && seq==q.consumed && seq>q.painted);
    nested();
    *r=(struct i49_receipt){g,seq};
    switch(receipt_mode){
    case 1:return SM_BUSY;
    case 2:r->generation--;break;
    case 3:r->seq--;break;
    case 4:return SM_ALREADY;
    case 5:who++;break;
    case 6:q.route.live.generation=0;break;
    case 7:return SM_QUARANTINED;
    default:frames++;
    }
    return SM_OK;
}
static const struct i49_driver driver={{&context,key,activate,settled},present,owner};
static const struct fl_api api;
static int attach(const struct iq47_binding *b) {
    assert(!bound.live && b && b->live==&q.route.live && b->live->generation==generation);
    assert(b->live->owner==17 && b->api==&api && b->dispatch && b->settled);
    if(busy_bind) return SM_BUSY;
    bound=*b;
    if(change_owner_on_bind) who++;
    opened++;
    return SM_OK;
}
static int refresh(struct iq48_result *r) {
    r->pending=refresh_busy || !bound.settled(bound.context);
    return r->refresh=r->pending?SM_BUSY:refresh_result;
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
static const struct iq48_ui table={IQ48_VERSION,sizeof table,sizeof bound,sizeof q.route.live,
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
static int start(void){return i49_open(&q,&api,&driver,17,generation,5,400);}
static void fresh(void){
    assert(!bound.live && !inside && !level);
    q=(struct i49_queue){0};generation++;
    refresh_result=receipt_mode=0;
    who=17;
    assert(start()==SM_OK && start()==SM_BUSY);
}
static void send(unsigned kind,unsigned contacts,unsigned keys,unsigned timer){
    struct i49_event e=event(kind,contacts,keys);
    e.timer=timer;
    assert(i49_post(&q,&e)==SM_OK);
    assert(i49_post(&q,&e)==SM_ALREADY);
}
static void tap(void){
    send(T48_DOWN,1,0,0);
    send(T48_UP,0,0,0);
}
static void stop(void){
    who=17;
    assert(i49_close(&q,generation,1,1)==SM_OK && q.closed && !bound.live);
    level=0;
}
static void probes(void){
    fresh();
    tap();
    nested_owner=1;
    int rc=i49_step(&q,generation);
    assert(nested_rc==SM_BUSY && rc==SM_OK && q.consumed==1);
    printf("owner_nested=%d outer=%d consumed=%llu\n",nested_rc,rc,(unsigned long long)q.consumed);
    stop();
    fresh();
    for(int j=0;j<I49_CAPACITY/2;j++)tap();
    struct i49_event e=event(T48_DOWN,1,0);
    assert(i49_post(&q,&e)==SM_BUSY);
    assert(i49_step(&q,generation)==SM_OK);
    e.value.hit=T48_NR;
    rc=i49_post(&q,&e);
    assert(rc==SM_OBSERVATION && q.fault==rc);
    printf("changed_retry=%d\n",rc);
    stop();
}
static void step(void){
    uint64_t n=q.consumed;
    assert(i49_step(&q,generation)==SM_OK && q.consumed==n+1);
}
static void paint(void){
    assert(q.route.awaiting && q.route.awaiting==q.consumed);
    assert(i49_frame(&q,generation)==SM_OK && q.painted==q.consumed);
    assert(i49_frame(&q,generation)==SM_ALREADY);
}
static void ring(void){
    fresh();
    unsigned before=photo;
    struct i49_event first=event(T48_DOWN,1,0);
    for(unsigned i=0;i<I49_CAPACITY/2;i++)tap();
    assert(q.count==I49_CAPACITY && q.peak==I49_CAPACITY);
    struct i49_event hold=event(T48_DOWN,1,0);
    assert(i49_post(&q,&hold)==SM_BUSY && i49_post(&q,&hold)==SM_BUSY);
    busy_dispatch=1;
    assert(i49_step(&q,generation)==SM_BUSY && !q.consumed);
    busy_dispatch=0;
    for(unsigned i=0;i<I49_CAPACITY/2;i++){
        step();step();
        assert(i49_step(&q,generation)==SM_BUSY);
        paint();
    }
    assert(q.count==0 && i49_clear(&q,generation)==SM_BUSY);
    assert(i49_close(&q,generation,1,0)==SM_BUSY);
    assert(i49_post(&q,&hold)==SM_OK);
    hold.value.hit=T48_NR;hold.value.keys=3;
    send(T48_UP,0,0,0);
    step();step();paint();
    assert(photo==before+I49_CAPACITY/2+1 && i49_post(&q,&first)==SM_ALREADY);
    assert(i49_clear(&q,generation)==SM_OK);
    assert(i49_close(&q,generation,1,0)==SM_OK);
}
static void boundaries(void){
    fresh();
    unsigned a=photo,n=entries;
    tap();tap();
    q.route.live.outer_depth=1;
    assert(i49_step(&q,generation)==SM_BUSY);
    q.route.live.outer_depth=0;
    q.route.live.drawing=1;
    assert(i49_step(&q,generation)==SM_BUSY);
    q.route.live.drawing=0;
    step();
    refresh_busy=1;
    reenter=1;
    step();
    assert(q.route.state.pending && q.count==2 && photo==a+1);
    for(unsigned i=0;i<1024;i++)assert(i49_step(&q,generation)==SM_BUSY);
    refresh_busy=0;
    assert(i49_step(&q,generation)==SM_OK && q.consumed==2 && q.count==2);
    receipt_mode=1;
    reenter=1;
    assert(i49_frame(&q,generation)==SM_BUSY && !q.painted);
    assert(i49_step(&q,generation)==SM_BUSY && entries==n+2);
    receipt_mode=0;
    paint();step();step();paint();
    assert(photo==a+2 && entries==n+4 && !q.count);
    stop();
}
static void receipts(void){
    const int expected[]={0,0,SM_OBSERVATION,SM_OBSERVATION,SM_INVALID,
                           SM_OWNER,SM_GENERATION,SM_QUARANTINED};
    for(int i=2;i<=7;i++){
        fresh();
        tap();tap();
        step();step();receipt_mode=i;
        assert(i49_frame(&q,generation)==expected[i] && q.fault==expected[i] && !q.painted);
        who=17;
        assert(i49_step(&q,generation)==expected[i] && q.consumed==2);
        assert(i49_frame(&q,generation)==expected[i]);
        stop();
    }
}
static void fault(void){
    for(unsigned i=0;i<2;i++){
        fresh();
        tap();tap();
        unsigned n=photo;
        step();
        if(i){refresh_busy=1;step();refresh_busy=0;}
        refresh_result=SM_QUARANTINED;
        assert(i49_step(&q,generation)==SM_QUARANTINED && q.fault==SM_QUARANTINED);
        refresh_result=SM_OK;
        assert(i49_step(&q,generation)==SM_QUARANTINED && photo==n+1 && q.consumed==2);
        assert(i49_close(&q,generation,1,0)==SM_QUARANTINED);
        stop();
    }
}
static void malformed(void){
    for(unsigned i=0;i<10;i++){
        fresh();
        send(T48_KEY,0,1,0);
        struct i49_event e=event(T48_KEY,0,0);
        switch(i){
        case 0:e.value.seq++;break;
        case 1:e.value.seq=0;break;
        case 2:e.value.ms=0;break;
        case 3:e.timer=1;break;
        case 4:e.value.kind=T48_IDLE;break;
        case 5:e.value.keys=1;break;
        case 6:e.value.seq=1;break;
        case 7:e.timer=2;break;
        case 8:e.value.keys=2;e.timer=1;break;
        case 9:e.value.kind=T48_UP;e.timer=1;break;
        }
        assert(i49_post(&q,&e)==SM_OBSERVATION && q.fault==SM_OBSERVATION);
        assert(i49_step(&q,generation)==SM_OBSERVATION && !q.consumed);
        stop();
    }
}
static void keys_and_exit(void){
    fresh();
    unsigned n=key_calls,t=timers,a=photo;
    struct i49_event e=event(T48_KEY,0,1);
    assert(i49_post(&q,&e)==SM_OK);
    e.value.keys=0;e.timer=1;
    send(T48_DOWN,1,1,0);
    for(unsigned i=0;i<3;i++)send(T48_KEY,1,1,1);
    send(T48_UP,0,1,0);
    send(T48_KEY,0,0,0);
    reenter=1;
    step();
    assert(level==1 && i49_close(&q,generation,1,0)==SM_BUSY);
    while(q.count)step();
    paint();
    assert(!level && key_calls-n==5 && timers-t==3 && photo==a);
    assert(i49_close(&q,generation,0,0)==SM_INVALID);
    assert(i49_close(&q,generation,1,2)==SM_INVALID);
    not_settled=1;
    assert(i49_close(&q,generation,1,0)==SM_BUSY);
    not_settled=0;
    assert(i49_close(&q,generation,1,0)==SM_OK);
    fresh();
    send(T48_KEY,0,1,0);step();send(T48_KEY,0,0,0);
    busy_retire=1;
    assert(i49_close(&q,generation,1,1)==SM_BUSY && q.closing);
    assert(i49_step(&q,generation)==SM_BUSY && i49_frame(&q,generation)==SM_BUSY);
    assert(i49_close(&q,generation-1,1,1)==SM_GENERATION);
    busy_retire=0;
    stop();
    assert(!q.count && i49_step(&q,generation)==SM_NOT_ATTACHED);
}
static void stale(void){
    fresh();
    uint64_t old=generation-1;
    struct i49_event e=event(T48_IDLE,0,0);
    e.value.generation=old;
    assert(i49_post(&q,&e)==SM_GENERATION);
    e.value.generation=generation;
    e.value.kind=T48_BACK;
    assert(i49_post(&q,&e)==SM_INVALID);
    e.value.kind=T48_LEAVE;
    assert(i49_post(&q,&e)==SM_INVALID);
    tap();
    assert(i49_step(&q,old)==SM_GENERATION && i49_clear(&q,old)==SM_GENERATION);
    assert(i49_frame(&q,old)==SM_GENERATION && i49_close(&q,old,1,1)==SM_GENERATION);
    who++;
    assert(i49_step(&q,generation)==SM_OWNER && !q.consumed);
    assert(i49_close(&q,generation,1,1)==SM_OWNER);
    who=17;
    step();step();
    assert(i49_frame(&q,old)==SM_GENERATION && !q.painted);
    paint();
    stop();
}
/* Independent prefix model: odd entries start a tap and each even entry
 * needs one receipt before the next odd entry can be consumed. */
static void long_stream(void){
    fresh();
    unsigned posted=0,consumed=0,painted=0,a=photo,n=entries,f=frames;
    unsigned full=0,delivery_busy=0,receipt_busy=0;
    uint32_t seed=1234567;
    for(unsigned i=0;painted<4096;i++){
        assert(i<100000);
        seed=seed*1664525u+1013904223u;
        if(posted<4096 && (seed>>30)!=0){
            unsigned down=!(posted&1);
            struct i49_event e=event(down?T48_DOWN:T48_UP,down,0);
            e.value.seq=posted+1;
            e.value.ms=posted+1;
            if(posted-consumed==I49_CAPACITY){
                assert(i49_post(&q,&e)==SM_BUSY);
                full++;
            }else{
                assert(i49_post(&q,&e)==SM_OK);
                posted++;
            }
        }
        if(consumed>painted && !(consumed&1)){
            assert(i49_step(&q,generation)==SM_BUSY);
            receipt_mode=(seed>>28)&1;
            if(receipt_mode){assert(i49_frame(&q,generation)==SM_BUSY);receipt_busy++;}
            else {paint();painted=consumed;}
            receipt_mode=0;
        }else if(consumed<posted){
            busy_dispatch=(seed>>27)&1;
            if(busy_dispatch){assert(i49_step(&q,generation)==SM_BUSY);delivery_busy++;}
            else {step();consumed++;}
            busy_dispatch=0;
        }else assert(i49_step(&q,generation)==SM_ALREADY);
        assert(q.count==posted-consumed && q.accepted==posted && q.consumed==consumed);
        assert(q.painted==painted && entries==n+consumed);
        assert(frames==f+painted/2 && photo==a+consumed/2);
    }
    assert(full && delivery_busy && receipt_busy && i49_clear(&q,generation)==SM_OK);
    printf("model=%u full=%u delivery_busy=%u receipt_busy=%u\n",posted,full,delivery_busy,receipt_busy);
    stop();
}
static void owner_lost_during_bind(void){
    assert(!bound.live && !inside && !level && who==17);
    unsigned deliveries=entries,bindings=opened,closes=retired;
    q=(struct i49_queue){0};
    generation++;
    change_owner_on_bind=1;
    int rc=start();
    change_owner_on_bind=0;
    assert(rc==SM_OWNER && q.fault==SM_OWNER && q.generation==generation);
    assert(q.owner==17 && who!=17 && bound.live==&q.route.live);
    assert(bound.live->generation==generation && opened==bindings+1 && retired==closes);
    assert(i49_close(&q,generation,1,1)==SM_OWNER && bound.live);
    who=17;
    struct i49_event e=event(T48_DOWN,1,0);
    assert(start()==SM_BUSY && i49_post(&q,&e)==SM_OWNER);
    assert(i49_step(&q,generation)==SM_OWNER && i49_frame(&q,generation)==SM_OWNER);
    assert(i49_clear(&q,generation)==SM_OWNER && i49_close(&q,generation,1,0)==SM_OWNER);
    assert(i49_close(&q,generation,0,1)==SM_INVALID && !q.closing);
    busy_retire=1;
    assert(i49_close(&q,generation,1,1)==SM_BUSY && q.closing && !q.closed);
    assert(bound.live && i49_step(&q,generation)==SM_BUSY && retired==closes);
    busy_retire=0;
    assert(i49_close(&q,generation,1,1)==SM_OK && q.closed && !bound.live);
    assert(retired==closes+1 && deliveries==entries && q.consumed==0);
    puts("owner_lost_during_bind=isolated_close_after_busy");
}
int main(void){
    probes();ring();boundaries();receipts();fault();malformed();keys_and_exit();stale();owner_lost_during_bind();long_stream();
    assert(opened==retired && checks==3 && nr==0);
    printf("sessions=%u consumed=%u frames=%u nested=%u keys=%u timers=%u photo=%u\n",
           opened,entries,frames,checks,key_calls,timers,photo);
    return 0;
}
