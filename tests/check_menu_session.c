#include "menu42_input/input.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef NDEBUG
#error assertions required
#endif
struct fixture {
    struct iq42_session s;
    struct iq42_binding b;
    struct iq42_source src;
    uint64_t word;
    int down,up,repeat,ack,notices,pressed,release,quiet;
    int safe,lose,auto_zero,ack_rc,press_rc,finish_rc;
} static_data;
static struct fixture *f=&static_data;
static int id,other,timer;
static const struct fl_api api;
static unsigned nested;
static int turn(unsigned clock,uint64_t stamp){return iq42_turn(&f->s,&f->b,&api,clock,stamp);}
static int tick(void){return turn(IQ42_IDLE,0);}
static int change(void){return turn(IQ42_CHANGE,f->src.stamp);}
static int ack(unsigned v){return iq42_ack(&f->s,&f->b,&api,v);}
static void nested_check(void){
    assert(f->s.running);
    assert(tick()==IQ4KO_BUSY && ack(1)==SM_BUSY);
    nested++;
}
static void level(uint64_t v){
    assert(iq42_publish(&f->src,42,v)==IQ4KO_SENT);
    f->word=v;
}
static int quiet(const void *o){
    assert(o==f->b.owner && !f->s.ui.active && !f->s.ui.keys.held);
    nested_check();
    f->quiet++;
    if(f->lose==1) f->src.owner=&other;
    if(f->lose==2) f->src.drawing=1;
    if(f->lose==3) f->src.generation++;
    return f->safe;
}
static void interpret(void *o,void *e){
    assert(o==f->b.owner && f->s.ui.active && f->s.ui.keys.busy);
    nested_check();
    if(e==&timer){
        assert(f->word && f->word==f->s.ui.keys.held);
        f->repeat++;
        if(f->auto_zero==2) level(0);
        return;
    }
    assert(e==&f->word);
    if(f->word){
        assert(f->word==f->s.ui.keys.held);
        f->down++;
        if(f->auto_zero==1) level(0);
    } else f->up++;
}
static uintptr_t invoke(uintptr_t op,uintptr_t arg,uintptr_t n,uintptr_t b,uintptr_t c,uintptr_t d,uintptr_t e,uintptr_t g){
    nested_check();
    assert(!(b|c|d|e|g) && !f->src.outer_depth && !f->src.drawing);
    if(op==SM_ACK_NCM){
        const struct sm_ncm_ack_v2 *r=(void*)arg;
        assert(r->generation==7 && r->abi==SM_ABI && r->bytes==n && n==sizeof *r && !r->reserved);
        assert(r->observation_sequence==1 && (r->observation==1 || r->observation==2));
        assert(!f->s.ui.dirty && !f->s.ui.keys.held);
        f->ack++;
        return (uintptr_t)(intptr_t)f->ack_rc;
    }
    const struct iq4_turn40 *r=(void*)arg;
    assert(op==IQ4_TURN40 && r->generation==7 && r->abi==SM_ABI && r->bytes==n && n==sizeof *r && !r->reserved);
    assert(f->s.ui.active && !f->s.ui.keys.busy && !f->s.ui.keys.held);
    if(r->phase==IQ4_PRESS40){
        assert(f->word && f->word==f->src.level && r->serial==f->s.ui.keys.serial+1);
        f->pressed++;
        if(f->auto_zero==3)level(0);
        return (uintptr_t)(intptr_t)f->press_rc;
    }
    assert(r->phase==IQ4_RELEASE40 && r->serial==f->s.ui.keys.serial && f->safe==1);
    f->release++;
    if(!f->finish_rc) f->notices++;
    return (uintptr_t)(intptr_t)f->finish_rc;
}
static const struct fl_api api={FL_MAGIC,FL_ABI,sizeof api,invoke};
static void init(void){
    memset(f,0,sizeof *f);
    f->s.ui.attachment=7;
    f->s.ui.keys.generation=42;
    f->src=(struct iq42_source){.attachment=7,.generation=42,.owner=&id};
    f->b=(struct iq42_binding){&f->src,&f->word,&id,&f->word,&timer,interpret,quiet};
    f->safe=1;
}
static void rapid(void){
    for(unsigned a=1;a<=2;a++){
        init();
        assert(ack(0)==SM_OBSERVATION && ack(3)==SM_OBSERVATION && !f->ack);
        f->ack_rc=SM_BUSY;
        assert(ack(a)==SM_BUSY && !f->s.ack);
        f->ack_rc=a==1?SM_OK:SM_ALREADY;
        assert(ack(a)==f->ack_rc && f->s.ack && ack(a)==SM_ALREADY && f->ack==2);
        for(int i=0;i<1024;i++){
            uint64_t mask=UINT64_C(1)<<(i%64);
            level(mask);
            uint64_t stamp=f->src.stamp;
            assert(change()==IQ4KO_SENT && change()==IQ4KO_OLD && tick()==IQ4KO_PENDING);
            assert(iq42_publish(&f->src,42,mask)==IQ4KO_OLD);
            assert(iq42_publish(&f->src,42,mask==1?2:1)==IQ4KO_PENDING);
            assert(f->src.stamp==stamp && f->src.level==mask);
            if(i)assert(turn(IQ42_CHANGE,stamp-1)==IQ4KO_OLD);
            for(int j=0;j<3;j++) assert(turn(IQ42_REPEAT,stamp)==IQ4KO_SENT);
            level(0);
            if(i%3==0) assert(change()==IQ4KO_SENT);
            if(i%3==1) assert(tick()==IQ4KO_SENT);
            if(i%3==2) assert(turn(IQ42_REPEAT,stamp)==IQ4KO_DRAINED);
            assert(change()==IQ4KO_OLD && tick()==IQ4KO_OLD && turn(IQ42_REPEAT,stamp)==IQ4KO_OLD);
            assert(f->up==i+1 && f->down==f->up && f->up==f->notices && f->repeat==3*(i+1));
            assert(f->ack==2 && !f->s.ui.dirty && !f->s.ui.keys.held);
        }
    }
}
static void delayed(void){
    init(); f->auto_zero=1;
    level(1); assert(change()==IQ4KO_DRAINED && f->up==1 && f->down==1 && f->notices==1);
    init(); f->auto_zero=2;
    level(2); assert(change()==IQ4KO_SENT && turn(IQ42_REPEAT,1)==IQ4KO_SENT);
    assert(f->repeat==1 && !f->up && tick()==IQ4KO_SENT && f->notices==1);
    init(); level(1); assert(change()==IQ4KO_SENT);
    f->word=0;
    assert(turn(IQ42_REPEAT,1)==IQ4KO_UNCONFIRMED && tick()==IQ4KO_PENDING);
    level(0); f->word=2;
    assert(change()==IQ4KO_UNCONFIRMED && tick()==IQ4KO_PENDING && !f->up);
    f->word=0;
    assert(change()==IQ4KO_SENT && f->up==1);
    init();level(1);assert(change()==IQ4KO_SENT);
    level(0);level(2);
    assert(turn(IQ42_CHANGE,2)==IQ4KO_UNCONFIRMED && change()==IQ4KO_PENDING);
    assert(turn(IQ42_REPEAT,1)==IQ4KO_UNCONFIRMED && tick()==IQ4KO_PENDING);
    level(0);
    assert(tick()==IQ4KO_PENDING && change()==IQ4KO_PENDING && f->s.ui.keys.held==1);
    assert(!f->repeat && !f->up && !f->notices && f->down==1);
    init();level(1);level(0);level(4);
    assert(change()==IQ4KO_UNCONFIRMED && !f->pressed);
    init();level(1);assert(change()==IQ4KO_SENT);level(0);assert(change()==IQ4KO_SENT);
    level(4);level(0);level(8);assert(change()==IQ4KO_UNCONFIRMED && f->pressed==1);
}
static void probes(void){
    init();
    assert(ack(1)==SM_OK);
    int conflict=ack(2),unknown=ack(0);
    f->b.owner=f->src.owner=&other;
    level(1);
    int changed=change();
    assert(conflict==SM_OBSERVATION && unknown==SM_OBSERVATION);
    assert(changed==IQ4KO_BAD && !f->down);
    printf("conflict=%d unknown=%d owner_changed=%d owner_dispatch=%d ",conflict,unknown,changed,f->down);
    init();
    f->auto_zero=3;
    level(1);
    int rc=change();
    assert(rc==IQ4KO_BAD && f->s.stopped==SM_OBSERVATION && !f->up && !f->notices);
    printf("press_changed=%d zero_calls=%d notices=%d stopped=%d\n",rc,f->up,f->notices,f->s.stopped);
}
static void blockers(void){
    init();level(1);
    f->src.owner=&other;
    assert(change()==IQ4KO_BAD && ack(1)==SM_OWNER && !f->pressed && !f->ack);
    f->src.owner=&id; f->src.generation++;
    assert(change()==IQ4KO_BAD && ack(1)==SM_GENERATION && !f->pressed && !f->ack);
    f->src.generation--; f->src.attachment++;
    assert(change()==IQ4KO_BAD && ack(1)==SM_GENERATION && !f->pressed && !f->ack);
    init();level(1);
    f->src.drawing=1;
    assert(change()==IQ4KO_BUSY && ack(1)==SM_BUSY);
    f->src.drawing=0;f->src.outer_depth=1;
    assert(change()==IQ4KO_BUSY && ack(1)==SM_BUSY && !f->pressed && !f->down && !f->ack);
    f->src.outer_depth=0; f->press_rc=SM_BUSY;
    assert(change()==IQ4KO_BUSY && !f->s.down_stamp && !f->s.ui.dirty && !f->down);
    f->press_rc=SM_OK; assert(change()==IQ4KO_SENT && ack(1)==SM_BUSY);
    level(0); f->src.drawing=1;
    assert(change()==IQ4KO_BUSY && tick()==IQ4KO_BUSY && !f->up);
    f->src.drawing=0; f->safe=0;
    assert(tick()==IQ4KO_SENT && f->up==1 && !f->release && f->s.ui.dirty);
    assert(ack(1)==SM_BUSY && !f->ack);
    f->safe=2;
    for(int i=0;i<32;i++) assert(tick()==IQ4KO_OLD && f->s.ui.dirty && !f->release);
    level(4); f->safe=1; f->lose=2;
    assert(change()==IQ4KO_BUSY && !f->release && f->s.ui.dirty);
    f->src.drawing=0; f->lose=0; f->finish_rc=SM_BUSY;
    assert(change()==IQ4KO_BUSY && !f->notices && f->s.ui.dirty && f->release==1);
    f->finish_rc=SM_OK;
    assert(change()==IQ4KO_BUSY && !f->s.ui.dirty && f->notices==1 && f->down==1);
    assert(change()==IQ4KO_SENT && f->down==2);
    level(0);assert(change()==IQ4KO_SENT && f->up==2 && f->notices==2);
    assert(ack(1)==SM_OK && f->ack==1);
    for(int i=1;i<=3;i+=2){
        init();level(8);assert(change()==IQ4KO_SENT);
        level(0);f->lose=i;
        assert(change()==IQ4KO_SENT && f->s.stopped<0 && f->s.ui.dirty && !f->release);
        f->src.owner=&id;f->src.generation=42;
        assert(tick()==IQ4KO_BAD && !f->notices);
    }
    init();level(8);f->press_rc=SM_INVALID;
    assert(change()==IQ4KO_BAD && f->s.stopped==SM_INVALID && !f->down && !f->s.ui.dirty);
    init();level(8);assert(change()==IQ4KO_SENT);level(0);f->finish_rc=SM_OWNER;
    assert(change()==IQ4KO_SENT && f->s.stopped==SM_OWNER && f->s.ui.dirty);
    assert(tick()==IQ4KO_BAD && f->release==1 && !f->notices);
    init();f->ack_rc=SM_OWNER;assert(ack(1)==SM_OWNER);
    level(1);assert(change()==IQ4KO_BAD && !f->down && !f->notices);
}
static void malformed(void){
    init();
    assert(turn(9,0)==IQ4KO_BAD && turn(IQ42_CHANGE,0)==IQ4KO_BAD && turn(IQ42_IDLE,1)==IQ4KO_BAD);
    assert(iq42_publish(&f->src,0,1)==IQ4KO_BAD && iq42_publish(&f->src,41,1)==IQ4KO_BAD);
    assert(iq42_publish(&f->src,42,3)==IQ4KO_BAD && !f->src.stamp);
    f->src.stamp=UINT64_MAX-1;
    assert(iq42_publish(&f->src,42,1)==IQ4KO_BAD);
    f->src.stamp=UINT64_MAX-2;level(1);level(0);
    assert(iq42_publish(&f->src,42,1)==IQ4KO_BAD);
    init();f->s.ui.keys.serial=UINT64_MAX;level(1);
    assert(change()==IQ4KO_UNCONFIRMED && !f->pressed);
    init();level(2);f->word=4;
    assert(change()==IQ4KO_UNCONFIRMED && !f->pressed);
    f->word=2;f->b.timer=&f->word;
    assert(change()==IQ4KO_BAD && !f->pressed);
}
int main(void){
    setbuf(stdout,NULL);
    probes();rapid();delayed();blockers();malformed();
    printf("PASS down=2048 up=2048 notices=2048 repeat=6144 nested=%u\n",nested);return 0;
}
