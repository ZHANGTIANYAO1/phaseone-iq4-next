/* Host only. One serialized owner, pinned values and owner-local event storage. */
#define _POSIX_C_SOURCE 200809L
#include "ui_idle.h"
#include "../menu_idle_refresh/idle.h"
static unsigned expected_flags=IQ4_OWNER_AFTER_DISPATCH;
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#ifdef NDEBUG
#error assertions required
#endif

typedef struct iq4ko_event Event;
enum { SAMPLE=1, DISPATCH=2, REFRESH=4 };
struct fixture {
    struct iq4ko_ui ui;
    struct iq4ko_driver driver;
    struct fl_api api;
    Event down,up,timer;
    const Event *published;
    uint64_t value, key, released, pulse;
    int refresh_rc;
    unsigned pins, down_calls, up_calls, repeats, paints, samples, in_dispatch;
    unsigned release_on_down, reenter, attempted;
};
static struct fixture f;
static const uint64_t GEN=UINT64_C(0x1234567887654321);
static const uint64_t ATT=UINT64_C(0xabcdef0102030405);

static int run(const Event *e, unsigned photo) {
    return iq4ko_ui_run(&f.ui,&f.driver,e,&f.api,photo);
}

static void nested(unsigned where) {
    if (!(f.reenter&where) || (f.attempted&where)) return;
    f.attempted |= where;
    const struct iq4ko_ui saved=f.ui;
    assert(run(&f.down,1)==IQ4KO_BUSY);
    assert(run(NULL,0)==IQ4KO_BUSY);
    assert(f.ui.keys.held==saved.keys.held && f.ui.keys.serial==saved.keys.serial);
    assert(f.ui.active==saved.active && f.ui.dirty==saved.dirty);
}

static void publish(const Event *e) {
    f.published=e;
    f.value=e?e->mask:UINT64_MAX;
}

static const Event *sample(void *src) {
    assert(src==&f && f.ui.active);
    ++f.samples;
    nested(SAMPLE);
    return f.pins && f.published && f.value==f.published->mask ? f.published : NULL;
}

static void dispatch(void *owner,void *event) {
    assert(owner==&f && f.ui.active && f.ui.keys.busy && !f.in_dispatch);
    f.in_dispatch=1;
    nested(DISPATCH);
    if(event==&f.key) {
        assert(f.ui.keys.held==f.down.mask);
        ++f.down_calls;
        if(f.release_on_down) publish(&f.up);
    } else if(event==&f.released) {
        assert(!f.ui.keys.held);
        ++f.up_calls;
    } else {
        assert(event==&f.pulse && f.ui.keys.held);
        ++f.repeats;
    }
    f.in_dispatch=0;
}

static uintptr_t invoke(uintptr_t op,uintptr_t a,uintptr_t len,uintptr_t b,
                        uintptr_t c,uintptr_t d,uintptr_t e,uintptr_t g) {
    const struct iq4_owner_refresh_v2 *r=(const void *)a;
    assert(op==IQ4_OWNER_REFRESH_V2 && a && len==24 && !(b|c|d|e|g));
    assert(r->abi==SM_ABI && r->generation==ATT && r->bytes==sizeof(*r));
    assert(r->flags==expected_flags && !r->reserved);
    assert(f.ui.active && !f.ui.keys.busy && !f.ui.keys.held && !f.in_dispatch);
    ++f.paints;
    nested(REFRESH);
    return (uintptr_t)(intptr_t)f.refresh_rc;
}

static void reset(void) {
    memset(&f,0,sizeof f);
    f.ui.attachment=ATT;
    f.ui.keys.generation=GEN;
    f.driver=(struct iq4ko_driver){dispatch,sample,&f,&f};
    f.api=(struct fl_api){FL_MAGIC,FL_ABI,sizeof(f.api),invoke};
    f.down=(Event){GEN,17,UINT64_C(1)<<63,&f.key,IQ4KO_DOWN};
    f.up=(Event){GEN,17,0,&f.released,IQ4KO_UP};
    f.timer=(Event){GEN,17,0,&f.pulse,IQ4KO_TIMER};
    f.pins=1;
    publish(&f.down);
}

static void validity(void) {
    reset();
    Event bad=f.down;
    bad.generation++;
    assert(run(&bad,1)==IQ4KO_OLD);
    bad=f.down; bad.serial=0;
    assert(run(&bad,1)<=0);
    assert(run(&f.up,0)==IQ4KO_OLD && run(&f.timer,0)==IQ4KO_OLD);
    assert(!f.samples && !f.down_calls);
    assert(run(NULL,1)==IQ4KO_BAD && run(&f.up,1)==IQ4KO_BAD && run(&f.down,2)==IQ4KO_BAD);
    assert(iq4ko_ui_run(NULL,&f.driver,&f.down,&f.api,1)==IQ4KO_BAD);
    assert(iq4ko_ui_run(&f.ui,NULL,&f.down,&f.api,1)==IQ4KO_BAD);
    f.driver.sample=NULL;
    assert(run(&f.down,1)==IQ4KO_BAD);
    reset(); f.ui.attachment=0;
    assert(run(&f.down,1)==IQ4KO_BAD);
    reset(); f.ui.keys.generation=0;
    assert(run(&f.down,1)==IQ4KO_BAD);
    for(unsigned i=0;i<3;i++){
        reset();
        bad=f.down;
        if(i==0) bad.mask=3;
        if(i==1) bad.mask=0;
        if(i==2) bad.event=NULL;
        publish(&bad);
        assert(run(&bad,1)==IQ4KO_BAD && !f.down_calls && !f.ui.keys.held);
    }
    for(unsigned i=0;i<7;i++){
        reset();
        bad=f.down;
        if(i==0) bad.mask=8;
        if(i==1) bad.serial++;
        if(i==2) bad.generation++;
        if(i==3) bad.event=&f.pulse;
        if(i==4) bad.kind=IQ4KO_UP;
        publish(&bad);
        if(i==5) f.pins=0;
        if(i==6) f.value=0;
        assert(run(&f.down,1)==IQ4KO_UNCONFIRMED);
        assert(!f.down_calls && !f.ui.keys.held && !f.ui.dirty && f.samples==1);
    }
}

static void sequence(void) {
    reset();
    assert(run(&f.down,1)==IQ4KO_SENT && f.ui.dirty && !f.paints);
    assert(run(&f.down,1)==IQ4KO_OLD);
    Event next=f.down;
    next.serial++;
    assert(run(&next,1)==IQ4KO_PENDING);
    assert(run(NULL,0)==IQ4KO_PENDING);
    Event wrong=f.up;
    wrong.serial--;
    publish(&wrong);
    assert(run(&wrong,0)==IQ4KO_OLD && run(NULL,0)==IQ4KO_PENDING);
    wrong=f.up; wrong.generation--;
    publish(&wrong);
    assert(run(&wrong,0)==IQ4KO_OLD && run(NULL,0)==IQ4KO_PENDING);
    publish(&f.up); f.value=f.down.mask;
    assert(run(&f.up,0)==IQ4KO_UNCONFIRMED && run(NULL,0)==IQ4KO_PENDING);
    assert(!f.paints && !f.up_calls && f.ui.keys.held);
    publish(&f.up);
    assert(run(NULL,0)==IQ4KO_SENT && f.up_calls==1 && f.paints==1);
    assert(run(&f.up,0)==IQ4KO_OLD && run(&f.timer,0)==IQ4KO_OLD);
    assert(run(&f.down,1)==IQ4KO_OLD && f.down_calls==1);
    publish(&next);
    assert(run(&next,0)==IQ4KO_SENT);
    f.up.serial++;
    publish(&f.up);
    assert(run(&f.up,0)==IQ4KO_SENT && f.paints==1 && f.up_calls==2);
    reset();
    f.down.serial=f.up.serial=UINT64_MAX;
    f.release_on_down=1;
    assert(run(&f.down,1)==IQ4KO_DRAINED && f.paints==1);
    f.down.serial=1;
    assert(run(&f.down,1)==IQ4KO_OLD);
}

static void repeat_and_reentry(void) {
    reset();
    f.reenter=SAMPLE|DISPATCH|REFRESH;
    assert(run(&f.down,1)==IQ4KO_SENT);
    for(unsigned i=0;i<128;i++) assert(run(&f.timer,0)==IQ4KO_SENT);
    assert(f.repeats==128 && !f.paints && f.ui.dirty);
    publish(&f.up);
    assert(run(&f.timer,0)==IQ4KO_DRAINED);
    assert(f.up_calls==1 && f.repeats==128 && f.paints==1 && !f.ui.dirty);
    assert(f.attempted==7 && !f.ui.active && !f.ui.keys.busy);
    assert(run(&f.timer,0)==IQ4KO_OLD);
}

static void refresh_cases(void) {
    reset(); f.release_on_down=1;
    f.refresh_rc=SM_BUSY;
    assert(run(&f.down,1)==IQ4KO_DRAINED && f.paints==1 && f.ui.dirty);
    assert(f.ui.refresh_result==SM_BUSY && !f.ui.keys.held);
    assert(run(&f.down,1)==IQ4KO_OLD && f.paints==1);
    assert(run(NULL,0)==IQ4KO_OLD && f.paints==2 && f.ui.dirty);
    f.refresh_rc=SM_OK;
    assert(run(NULL,0)==IQ4KO_OLD && f.paints==3 && !f.ui.dirty);
    assert(f.ui.refresh_result==SM_OK && f.down_calls==1 && f.up_calls==1);
    assert(run(NULL,0)==IQ4KO_OLD && f.paints==3);
    int failures[]={SM_ALREADY,SM_INVALID,SM_OWNER,SM_GENERATION,SM_NOT_ATTACHED,
                    SM_QUARANTINED,SM_CREATE,SM_PROFILE,SM_UNAVAILABLE,SM_OBSERVATION};
    for(unsigned i=0;i<sizeof(failures)/sizeof(failures[0]);i++){
        reset(); f.release_on_down=1; f.refresh_rc=failures[i];
        assert(run(&f.down,1)==IQ4KO_DRAINED);
        assert(f.ui.refresh_result==failures[i] && !f.ui.dirty && f.paints==1);
        assert(run(NULL,0)==IQ4KO_OLD && f.paints==1);
    }
}

static void boundaries(void) {
    reset();
    assert(iq4ko_ui_run(&f.ui,&f.driver,&f.down,NULL,1)==IQ4KO_SENT);
    assert(f.down_calls==1 && f.ui.dirty && !f.paints);
    publish(&f.up);
    assert(iq4ko_ui_run(&f.ui,&f.driver,&f.up,NULL,0)==IQ4KO_SENT);
    assert(f.up_calls==1 && !f.ui.keys.held && !f.ui.dirty && !f.paints);
    assert(f.ui.refresh_result==SM_INVALID && run(NULL,0)==IQ4KO_OLD && !f.paints);
    for(int i=0;i<4;i++) {
        reset(); f.release_on_down=1;
        if(i==0) f.api.magic=0;
        if(i==1) f.api.abi++;
        if(i==2) f.api.bytes--;
        if(i==3) f.api.invoke=NULL;
        assert(run(&f.down,1)==IQ4KO_DRAINED);
        assert(f.down_calls==1 && f.up_calls==1 && !f.paints && !f.ui.dirty);
        assert(f.ui.refresh_result==SM_INVALID && run(NULL,0)==IQ4KO_OLD && !f.paints);
    }
    for(int i=0;i<10;i++){
        reset();
        assert(run(&f.down,1)==IQ4KO_SENT);
        Event stale=f.down;
        if(i==0) f.pins=0;
        if(i==1) f.value=0;
        if(i==2) {stale=f.up; stale.serial++;}
        if(i==3) stale.generation--;
        if(i==4) stale.mask=8;
        if(i==5) stale.event=NULL;
        if(i==6) stale=f.timer;
        if(i==7) stale.kind=IQ4KO_UP;
        if(i==8) stale.serial++;
        if(i==9) {stale=f.up; stale.generation++;}
        if(i>=2) publish(&stale);
        assert(run(&f.timer,0)==IQ4KO_UNCONFIRMED);
        assert(!f.repeats && f.ui.keys.held && f.ui.dirty && !f.up_calls && !f.paints);
        f.pins=1;
        publish(&f.up);
        assert(run(&f.timer,0)==IQ4KO_DRAINED && f.up_calls==1 && f.paints==1);
    }
}

static void idle_cases(void) {
    reset();
    assert(iq4ko_ui_idle(NULL,&f.api)==SM_INVALID);
    assert(iq4ko_ui_idle(&f.ui,NULL)==SM_INVALID);
    assert(run(&f.down,0)==IQ4KO_SENT);
    assert(iq4ko_ui_idle(&f.ui,&f.api)==SM_BUSY && !f.paints);
    publish(&f.up);
    assert(run(&f.up,0)==IQ4KO_SENT && !f.paints);
    expected_flags=IQ4_OWNER_PHOTO_IDLE;
    f.reenter=REFRESH;
    assert(iq4ko_ui_idle(&f.ui,&f.api)==0 && f.paints==1);
    assert(f.attempted==REFRESH && !f.ui.active);
    f.refresh_rc=SM_ALREADY;
    assert(iq4ko_ui_idle(&f.ui,&f.api)==SM_ALREADY && f.paints==2);
    expected_flags=IQ4_OWNER_AFTER_DISPATCH;
    reset();
    f.refresh_rc=SM_BUSY;
    f.release_on_down=1;
    assert(run(&f.down,1)==IQ4KO_DRAINED && f.ui.dirty);
    f.refresh_rc=SM_OK;
    assert(iq4ko_ui_idle(&f.ui,&f.api)==SM_OK && !f.ui.dirty);
    assert(f.paints==2 && f.down_calls==1 && f.up_calls==1);
}

int main(void) {
    idle_cases();
    validity();
    sequence();
    repeat_and_reentry();
    refresh_cases();
    boundaries();
    puts("functional assertions passed");
    return 0;
}
