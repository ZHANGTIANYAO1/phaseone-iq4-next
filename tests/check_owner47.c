/* Serialized host contract. No system event loop or native UI is required. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include "owner47.h"

enum action { NONE, KEY_DOWN, KEY_UP, TIMER, TOUCH_DOWN, TOUCH_UP,
              NEST, CHANGE_OWNER, INVALIDATE, START_DRAW, ENTER_OUTER };
struct event { enum action what; struct event *child; unsigned deliveries; };
struct fixture {
    struct iq47_owner h;
    struct iq47_live live;
    struct fl_api api;
    struct iq47_binding binding;
    unsigned calls,dispatches,depth,keys,touches,timers;
    int sample,reply,reenter,change;
};
static struct fixture f;
static unsigned samples,total_calls,total_inputs,reentries,random_steps;
static uint64_t generation;
static unsigned refused_binds;
static void refuse_rebind(void) {
    struct iq47_live different={.owner=9,.generation=UINT64_MAX};
    struct iq47_binding replacement=f.binding;
    replacement.live=&different;
    unsigned depth=f.h.depth,pending=f.h.pending,inside=f.h.inside;
    int refresh=f.h.refresh;
    assert(iq47_bind(&f.h,&replacement)==SM_BUSY);
    assert(iq47_bind(&f.h,&f.binding)==SM_BUSY);
    assert(iq47_bind(&f.h,NULL)==SM_BUSY);
    assert(f.h.b.live==&f.live && f.h.b.api==&f.api && f.h.b.context==&f);
    assert(f.h.owner==7 && f.h.generation==generation);
    assert(f.h.depth==depth && f.h.pending==pending && f.h.inside==inside);
    assert(f.h.refresh==refresh);
    refused_binds+=3;
}
static int settled(const void *ctx) {
    const struct fixture *s=ctx;
    assert(s==&f && !s->h.depth && s->h.inside && s->h.pending);
    assert(!s->live.drawing && !s->live.outer_depth);
    samples++;
    return (s->keys || s->touches)?0:s->sample;
}
static uintptr_t invoke(uintptr_t op,uintptr_t p,uintptr_t n,uintptr_t a,
                        uintptr_t b,uintptr_t c,uintptr_t d,uintptr_t e) {
    assert(op==IQ4_OWNER_REFRESH_V2 && p && n==sizeof(struct iq4_owner_refresh_v2));
    assert(!(a|b|c|d|e));
    const struct iq4_owner_refresh_v2 *r=(const void *)p;
    assert(r->abi==SM_ABI && r->bytes==n && !r->reserved);
    assert(r->generation==generation && r->flags==IQ4_OWNER_PHOTO_IDLE);
    assert(f.h.inside && f.h.pending && !f.depth && !f.h.depth);
    assert(!f.keys && !f.touches && !f.live.outer_depth && !f.live.drawing);
    assert(f.live.owner==f.h.owner && f.live.generation==f.h.generation);
    ++f.calls; ++total_calls;
    if(f.reenter) {
        refuse_rebind();
        struct event nested={0};
        assert(iq47_idle(&f.h)==SM_BUSY);
        assert(iq47_deliver(&f.h,&nested)==SM_BUSY);
        assert(!nested.deliveries && f.h.inside && f.h.pending);
        reentries++;
    }
    if(f.change==INVALIDATE)f.live.generation=0;
    if(f.change==CHANGE_OWNER)++f.live.owner;
    return (uintptr_t)(intptr_t)f.reply;
}
static void dispatch(void *ctx,void *event) {
    struct fixture *s=ctx;
    struct event *ev=event;
    assert(s==&f && !s->h.inside && !s->live.drawing);
    assert(!ev->deliveries);
    ev->deliveries++;
    ++s->depth;
    assert(s->h.depth==s->depth && iq47_idle(&s->h)==SM_BUSY);
    refuse_rebind();
    ++s->dispatches; ++total_inputs;
    switch(ev->what) {
    case NONE:break;
    case KEY_DOWN:s->keys=1;break;
    case KEY_UP:s->keys=0;break;
    case TIMER:s->timers++;break;
    case TOUCH_DOWN:s->touches=1;break;
    case TOUCH_UP:s->touches=0;break;
    case CHANGE_OWNER:s->live.owner++;break;
    case INVALIDATE:s->live.generation=0;break;
    case START_DRAW:s->live.drawing=1;break;
    case ENTER_OUTER:s->live.outer_depth++;break;
    case NEST:{
        unsigned calls=s->calls,seen=samples;
        assert(ev->child && iq47_deliver(&s->h,ev->child)==SM_OK);
        assert(s->calls==calls && samples==seen && s->h.depth==s->depth);
        break;
    }}
    --s->depth;
}
static void init(void) {
    f=(struct fixture){.sample=1,.live={.owner=7,.generation=++generation},
        .api={FL_MAGIC,FL_ABI,sizeof(struct fl_api),invoke}};
    f.binding=(struct iq47_binding){&f.live,&f.api,&f,dispatch,settled};
    assert(iq47_bind(&f.h,&f.binding)==SM_OK);
    assert(f.h.refresh==SM_ALREADY && !f.h.pending && !f.h.depth && !f.h.inside);
}
static void send_one(enum action what) {
    struct event ev={.what=what};
    assert(iq47_deliver(&f.h,&ev)==SM_OK && ev.deliveries==1);
    assert(!f.depth && !f.h.depth && !f.h.inside);
}
static void contracts(void) {
    init();
    assert(iq47_bind(&f.h,&f.binding)==SM_BUSY);
    refuse_rebind();
    struct iq47_owner empty={0};
    struct event ev={0};
    assert(iq47_idle(NULL)==SM_INVALID && iq47_idle(&empty)==SM_INVALID);
    assert(iq47_deliver(NULL,&ev)==SM_INVALID && iq47_deliver(&empty,&ev)==SM_INVALID);
    assert(iq47_bind(NULL,&f.binding)==SM_INVALID && iq47_bind(&empty,NULL)==SM_INVALID);
    assert(iq47_deliver(&f.h,NULL)==SM_INVALID);
#define REJECT(field,value,want) do { \
    struct iq47_binding x=f.binding; struct fl_api api=f.api; struct iq47_live live=f.live; \
    x.live=&live; x.api=&api; field=(value); \
    assert(iq47_bind(&empty,&x)==(want) && !empty.b.live); \
} while(0)
    REJECT(x.live,NULL,SM_INVALID);REJECT(x.api,NULL,SM_INVALID);
    REJECT(x.context,NULL,SM_INVALID);REJECT(x.dispatch,NULL,SM_INVALID);
    REJECT(x.settled,NULL,SM_INVALID);REJECT(live.generation,0,SM_INVALID);
    REJECT(live.owner,0,SM_INVALID);REJECT(live.outer_depth,1,SM_BUSY);
    REJECT(live.drawing,1,SM_BUSY);REJECT(api.magic,0,SM_INVALID);
    REJECT(api.abi,0,SM_INVALID);REJECT(api.bytes,0,SM_INVALID);
    REJECT(api.invoke,NULL,SM_INVALID);
#undef REJECT
    f.h.depth=UINT_MAX;
    assert(iq47_deliver(&f.h,&ev)==SM_BUSY && iq47_idle(&f.h)==SM_BUSY);
    f.h.depth=0;
    for(unsigned i=0;i<10000;i++)assert(iq47_idle(&f.h)==SM_ALREADY);
    assert(!f.calls && !samples && !ev.deliveries && !f.dispatches);
}
static void ordering(void) {
    init();
    struct event leaf={0},mid={NEST,&leaf,0},root={NEST,&mid,0};
    f.reenter=1;
    assert(iq47_deliver(&f.h,&root)==SM_OK);
    assert(root.deliveries==1 && mid.deliveries==1 && leaf.deliveries==1);
    assert(f.dispatches==3 && f.calls==1 && !f.h.pending && reentries==1);
    send_one(KEY_DOWN);
    for(unsigned i=0;i<3;i++)send_one(TIMER);
    send_one(TOUCH_DOWN);send_one(KEY_UP);
    assert(f.keys==0 && f.timers==3 && f.h.pending && f.calls==1);
    send_one(TOUCH_UP);
    assert(f.calls==2 && f.dispatches==10 && !f.h.pending);
    f.sample=-1;send_one(NONE);
    f.sample=2;assert(iq47_idle(&f.h)==SM_BUSY);
    f.sample=0;assert(iq47_idle(&f.h)==SM_BUSY && f.calls==2);
    f.sample=1;assert(iq47_idle(&f.h)==SM_OK && f.calls==3);
    struct event waiting={0};
    send_one(START_DRAW);
    unsigned seen=samples;
    assert(iq47_deliver(&f.h,&waiting)==SM_BUSY && !waiting.deliveries);
    assert(iq47_idle(&f.h)==SM_BUSY && samples==seen);
    f.live.drawing=0;
    f.live.outer_depth=2;send_one(ENTER_OUTER);
    while(f.live.outer_depth){
        assert(iq47_idle(&f.h)==SM_BUSY && f.calls==3 && samples==seen);
        f.live.outer_depth--;
    }
    assert(iq47_idle(&f.h)==SM_OK && f.calls==4);
    assert(iq47_deliver(&f.h,&waiting)==SM_OK && waiting.deliveries==1 && f.calls==5);
}
static void retries(void) {
    init();f.reply=SM_BUSY;f.reenter=1;
    send_one(NONE);
    assert(f.h.pending && f.h.refresh==SM_BUSY && f.calls==1);
    refuse_rebind();
    assert(iq47_idle(&f.h)==SM_BUSY && f.calls==2);
    f.reply=SM_ALREADY;
    assert(iq47_idle(&f.h)==SM_ALREADY && !f.h.pending && f.calls==3 && f.dispatches==1);
    assert(iq47_idle(&f.h)==SM_ALREADY && f.calls==3);
    f.reply=SM_BUSY;send_one(NONE);
    f.reply=SM_OK;send_one(NONE);
    assert(!f.h.pending && f.calls==5 && f.dispatches==3);
    int errs[]={SM_OBSERVATION,SM_INVALID,SM_OWNER,SM_NOT_ATTACHED,SM_QUARANTINED,SM_GENERATION,2};
    for(unsigned i=0;i<sizeof errs/sizeof errs[0];i++){
        init();f.reply=errs[i];f.reenter=1;
        send_one(NONE);
        int expected=errs[i]>SM_ALREADY?SM_INVALID:errs[i];
        assert(f.h.refresh==expected && !f.h.pending);
        refuse_rebind();
        f.reply=SM_OK;
        unsigned seen=samples;
        for(unsigned j=0;j<32;j++){
            assert(iq47_idle(&f.h)==SM_ALREADY);
            send_one(NONE);
        }
        assert(f.h.refresh==expected && f.calls==1 && f.dispatches==33 && samples==seen);
    }
}
static void identities(void) {
    for(unsigned i=0;i<2;i++){
        enum action action=i?CHANGE_OWNER:INVALIDATE;
        int error=i?SM_OWNER:SM_GENERATION;
        struct event ev={0};
        init();
        send_one(KEY_DOWN);
        if(i)f.live.owner++;else f.live.generation++;
        refuse_rebind();
        unsigned seen=samples;
        assert(iq47_idle(&f.h)==error && iq47_deliver(&f.h,&ev)==error);
        assert(!ev.deliveries && !f.calls && samples==seen);
        init();send_one(action);
        refuse_rebind();
        assert(!f.h.pending && f.h.refresh==error && !f.calls);
        init();f.change=action;f.reply=SM_BUSY;
        send_one(NONE);
        assert(!f.h.pending && f.h.refresh==error && f.calls==1);
        assert(iq47_idle(&f.h)==error && !f.h.inside);
        init();
        struct event leaf={.what=action},root={NEST,&leaf,0};
        assert(iq47_deliver(&f.h,&root)==SM_OK && f.dispatches==2 && !f.calls);
        assert(f.h.refresh==error && !f.h.pending && !f.h.depth);
    }
}
static void model(void) {
    uint32_t seed=47;
    init();
    unsigned pending=0,delivered=0,called=0;
    for(unsigned i=0;i<50000;i++){
        seed=seed*1664525u+1013904223u;
        f.live.drawing=(seed>>16)&1;
        f.live.outer_depth=(seed>>18)&3;
        f.sample=(seed>>20)&1;
        f.reply=(seed>>22)&1?SM_BUSY:((seed>>23)&1?SM_OK:SM_ALREADY);
        f.reenter=(seed>>24)&1;
        unsigned input=(seed>>25)&1;
        unsigned accept=input && !f.live.drawing;
        if(accept){delivered++;pending=1;}
        unsigned attempt=pending && !f.live.drawing && !f.live.outer_depth && f.sample;
        int expected=input?(accept?SM_OK:SM_BUSY):(!pending?SM_ALREADY:attempt?f.reply:SM_BUSY);
        struct event e={0};
        int actual=input?iq47_deliver(&f.h,&e):iq47_idle(&f.h);
        assert(actual==expected && e.deliveries==accept);
        if(attempt){called++;pending=f.reply==SM_BUSY;}
        assert(f.h.pending==pending && f.calls==called && f.dispatches==delivered);
        assert(!f.h.inside && !f.h.depth);
        random_steps++;
    }
}
int main(void) {
    contracts();ordering();retries();identities();model();
    printf("steps=%u deliveries=%u snapshots=%u refreshes=%u reentries=%u rebinds_refused=%u\n",
        random_steps,total_inputs,samples,total_calls,reentries,refused_binds);
    return 0;
}
