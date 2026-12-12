#include <assert.h>
#include <stdio.h>
#include "menu_release_order/ui_owner.h"
#include "turn40.h"
#ifdef NDEBUG
#error assertions mandatory
#endif
enum {FMI_OK=0,FMI_ALREADY=1,FMI_BUSY=-20,FMI_FAULT=-21};
static struct {int menu,native; uint64_t owner,generation,turn_serial; unsigned turn_held;} module={1,9,9,7,0,0};
static int owner_matches(const int *v,uint64_t id){return (uint64_t)*v==id;}
static int busy,fault,dirty,notices,events,blocked,reentrant,req_busy;
static struct iq4ko_ui ui={.keys.generation=42,.attachment=7};
static struct iq4ko_event sample;
static const struct iq4ko_driver driver;
static const struct fl_api api;
static int fmi_photo_pending(int m){
    assert(m);return fault?FMI_FAULT:busy?FMI_BUSY:dirty?FMI_OK:FMI_ALREADY;
}
static int fmi_refresh_runtime(int m){
    assert(m && !ui.keys.held && !ui.keys.busy && ui.active && dirty);
    assert(iq4ko_ui_run(&ui,&driver,NULL,&api,0)==IQ4KO_BUSY);
    assert(iq4_turn40_send(&api,7,module.turn_serial,IQ4_RELEASE40)==SM_BUSY);
    reentrant++;notices++;dirty=0;return FMI_OK;
}
#include "transition.h"
static uintptr_t invoke(uintptr_t op,uintptr_t arg,uintptr_t n,uintptr_t b,uintptr_t c,uintptr_t d,uintptr_t e,uintptr_t f){
    assert(op==IQ4_TURN40 && n==32 && !(b|c|d|e|f));
    if(blocked)return (uintptr_t)(intptr_t)SM_BUSY;
    blocked=1;
    const struct iq4_turn40 *r=(void *)arg;
    int rc;
    if(req_busy && r->phase==IQ4_RELEASE40){req_busy=0;rc=SM_BUSY;}
    else rc=turn40(r);
    blocked=0;return (uintptr_t)(intptr_t)rc;
}
static const struct fl_api api={FL_MAGIC,FL_ABI,sizeof api,invoke};
static const struct iq4ko_event *peek(void *s){return s;}
static void dispatch(void *u,void *e){
    assert(u==&ui && e==&sample && ui.keys.busy && ui.active && module.turn_held);
    events++;
    if(sample.kind==IQ4KO_DOWN){
        busy=1;
        assert(iq4_turn40_send(&api,7,module.turn_serial,IQ4_RELEASE40)==SM_BUSY);
        dirty=1;busy=0;
    }
}
static const struct iq4ko_driver driver={dispatch,peek,&ui,&sample};
int main(void){
    assert(iq4_turn40_send(&api,6,1,1)==SM_GENERATION);
    module.native=8;assert(iq4_turn40_send(&api,7,1,1)==SM_OWNER);module.native=9;
    fault=1;assert(iq4_turn40_send(&api,7,1,1)==SM_QUARANTINED);fault=0;
    module.menu=0;assert(iq4_turn40_send(&api,7,1,1)==SM_NOT_ATTACHED);module.menu=1;
    assert(iq4_turn40_send(&api,7,1,0)==SM_INVALID);
    assert(iq4_turn40_send(&api,7,0,1)==SM_INVALID);
    for(int i=1;i<=200;i++){
        sample=(struct iq4ko_event){42,i,2,&sample,IQ4KO_DOWN};
        assert(iq4ko_ui_run(&ui,&driver,&sample,&api,0)==IQ4KO_SENT);
        assert(iq4ko_ui_run(&ui,&driver,&sample,&api,0)==IQ4KO_OLD);
        assert(iq4_turn40_send(&api,7,i+1,2)==SM_OBSERVATION);
        assert(iq4ko_ui_run(&ui,&driver,NULL,&api,0)==IQ4KO_PENDING);
        assert(notices==i-1);
        sample.kind=IQ4KO_UP;sample.mask=0;
        req_busy=i%2;
        assert(iq4ko_ui_run(&ui,&driver,&sample,&api,0)==IQ4KO_SENT);
        if(i%2){
            assert(ui.dirty && ui.refresh_result==SM_BUSY && notices==i-1);
            assert(iq4ko_ui_run(&ui,&driver,&sample,&api,0)==IQ4KO_BUSY);
            assert(iq4ko_ui_run(&ui,&driver,NULL,&api,0)==IQ4KO_OLD);
        }
        assert(notices==i && !ui.dirty && ui.refresh_result==0);
        assert(iq4_turn40_send(&api,7,i,2)==SM_ALREADY);
    }
    assert(events==400 && notices==200 && reentrant==200);
    /* A release with no dirty row must never call the notification callback. */
    assert(iq4_turn40_send(&api,7,201,IQ4_PRESS40)==SM_OK);
    assert(iq4_turn40_send(&api,7,201,IQ4_PRESS40)==SM_ALREADY);
    assert(iq4_turn40_send(&api,7,200,IQ4_RELEASE40)==SM_OBSERVATION);
    assert(iq4_turn40_send(&api,6,201,IQ4_RELEASE40)==SM_GENERATION);
    assert(iq4_turn40_send(&api,7,202,IQ4_PRESS40)==SM_BUSY);
    assert(module.turn_held && notices==200);
    assert(iq4_turn40_send(&api,7,201,IQ4_RELEASE40)==SM_ALREADY);
    assert(!module.turn_held && notices==200);
    puts("PASS presses=200 notices=200 busy_retries=100 callback_guards=200");
}
