#include "menu44_stream/stream.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef NDEBUG
#error checks require assertions
#endif
static struct q44_queue q;
static struct q44_input p;
static struct iq42_session s;
static struct iq42_source src;
static struct iq42_binding bind;
static int key,timer,owner,busy,inside;
static unsigned downs,ups,repeats,rejected,checks,problems;
static uint64_t t;
static int consume(unsigned type,uint64_t stamp,uint64_t now){
    ++checks;
    return q44_turn(&p,t,&q,&s,&bind,type,stamp,now);
}
static int change(uint64_t now){return consume(IQ42_CHANGE,src.stamp,now);}
static void reentry(void){
    struct q44_input old=p;
    assert(change(0)==IQ4KO_BUSY && change(UINT64_MAX)==IQ4KO_BUSY);
    assert(!memcmp(&old,&p,sizeof p));
    rejected+=2;
}
static uintptr_t invoke(uintptr_t op,uintptr_t req,uintptr_t size,uintptr_t a,
                        uintptr_t b,uintptr_t c,uintptr_t d,uintptr_t e){
    assert(op==IQ4_TURN40 && req && size==sizeof(struct iq4_turn40) && !(a|b|c|d|e));
    reentry();
    return busy?(uintptr_t)(intptr_t)SM_BUSY:SM_OK;
}
static const struct fl_api api={FL_MAGIC,FL_ABI,sizeof api,invoke};
static int quiet(const void *x){assert(x==&owner);return 1;}
static void interpret(void *x,void *event){
    assert(x==&owner && s.running);
    reentry();
    if(event==&timer){repeats++;return;}
    assert(event==&key);
    if(p.word){
        downs++;
        if(inside){
            assert(q44_emit(&p,t,&q,&s,&src,p.clock)==Q43_POSTED);
            reentry();
        }
    }else ups++;
}
static void start(void){
    t++;
    p=(struct q44_input){0};q=(struct q44_queue){0};
    assert(q44_open(&q,t,t+1,t+2)==Q43_POSTED);
    assert(q44_start(&p,t,20)==Q43_POSTED);
    s=(struct iq42_session){.ui={.keys={.generation=t+1},.attachment=t+2}};
    src=(struct iq42_source){t+1,t+2,0,0,&owner,0,0};
    bind=(struct iq42_binding){&src,&p.word,&owner,&key,&timer,interpret,quiet};
    assert(iq42_turn(&s,&bind,&api,IQ42_IDLE,0)==IQ4KO_OLD);
    busy=inside=0;
}
static void edge(uint64_t level,uint64_t at){
    assert(q44_capture(&p,t,p.serial+1,level,at)==Q43_POSTED);
}
static void tap(uint64_t level,uint64_t at){edge(level,at);edge(0,at);}
static int emit(uint64_t now){return q44_emit(&p,t,&q,&s,&src,now);}
static void blocked(uint64_t at,uint64_t now){
    start();tap(2,at);
    assert(emit(now)==1 && p.pressed_at==at);
    unsigned old=downs;
    busy=1;assert(change(now)==IQ4KO_BUSY && !s.ui.keys.held && old==downs);busy=0;
}
static void age(void){
    unsigned before=downs;
    blocked(0,0);assert(emit(500)==Q43_RETRY);
    assert(change(500)==Q44_EXPIRED && s.stopped && p.broken && downs==before);
    assert(change(501)==IQ4KO_BAD && emit(501)==Q43_DEAD);
    blocked(0,0);tap(1,1);
    assert(change(1)==Q44_RESYNC && s.stopped && downs==before);
    for(unsigned i=0;i<1000;i++){
        uint64_t at=(i&1)?0:UINT64_MAX-21;
        blocked(at,at+19);
        if(i%4==0 || i%4==1){
            assert(change(at+20)==IQ4KO_SENT);
            assert(emit(at+21)==1 && change(at+21)==IQ4KO_SENT);
        }else{
            assert(change(at+21)==Q44_EXPIRED && s.stopped);
        }
    }
    assert(downs-before==500);
    blocked(100,102);assert(change(101)==Q44_RESYNC && p.broken);
    assert(change(102)==Q44_RESYNC);
    printf("busy_window_accepted=500 expired=500 delayed500_rejected=1 back_retired=1 rewind=1\n");
}
static void held(void){
    start();edge(2,1);
    assert(emit(1)==1 && change(1)==1);
    for(int i=0;i<1000;i++)assert(consume(IQ42_REPEAT,1,500+i)==1);
    assert(repeats==1000);
    edge(0,2000);tap(1,2001);
    assert(emit(2002)==1 && consume(IQ42_REPEAT,1,2002)==IQ4KO_DRAINED);
    assert(emit(2002)==1 && change(2002)==1 && emit(2002)==1 && change(2002)==1);
    start();tap(2,10);
    assert(emit(10)==1);
    inside=1;
    assert(change(10)==IQ4KO_DRAINED && !s.ui.keys.held && !p.word && !p.count);
    start();tap(2,100);
    assert(emit(100)==1 && change(100)==1);
    assert(change(99)==Q44_RESYNC && p.broken && p.word==2);
    assert(emit(101)==1 && change(101)==1 && !s.ui.keys.held);
    assert(change(102)==Q44_RESYNC);
    start();tap(2,0);assert(emit(0)==1 && change(0)==1);
    assert(q44_capture(&p,t,4,0,1)==Q44_RESYNC);
    assert(consume(IQ42_REPEAT,1,1)==Q44_RESYNC);
    assert(emit(500)==1 && consume(IQ42_IDLE,0,500)==1);
    assert(change(500)==Q44_RESYNC);
    start();edge(2,0);assert(emit(0)==1 && change(0)==1);
    assert(q44_capture(&p,t,3,0,1)==Q44_RESYNC);
    assert(emit(500)==Q44_RESYNC && change(500)==Q44_RESYNC && s.ui.keys.held==2);
    blocked(0,0);
    assert(q44_capture(&p,t,4,0,1)==Q44_RESYNC && change(2)==Q44_RESYNC && !s.ui.keys.held);
    printf("repeats=1000 recorded_release_drained_after_gap=1 missing_release_preserved=1 callback_release=1\n");
}
static void stale(void){
    const char *names[]={"generation","attachment","key","timer","interpret","quiescent","source","owner","word","ticket","generation_src","attachment_src","closed"};
    for(int i=0;i<13;i++)for(int j=0;j<3;j++){
        blocked(10,10);
        struct iq42_source other=src;
        struct iq42_binding b=bind;
        uint64_t ticket=t;
        switch(i){
            case 0:s.ui.keys.generation++;break;
            case 1:s.ui.attachment++;break;
            case 2:b.key=&owner;break;
            case 3:b.timer=&owner;break;
            case 4:b.interpret=NULL;break;
            case 5:b.quiescent=NULL;break;
            case 6:b.source=&other;break;
            case 7:b.owner=&key;break;
            case 8:b.word=&other.level;break;
            case 9:ticket--;break;
            case 10:src.generation++;break;
            case 11:src.attachment++;break;
            case 12:assert(q43_close(&q.current,t)==Q43_RETIRED);break;
        }
        struct q44_input old=p;
        uint64_t now=j==0?11:j==1?9:31;
        int rc=q44_turn(&p,ticket,&q,&s,&b,IQ42_CHANGE,1,now);
        if(rc!=IQ4KO_BAD || p.broken || s.stopped || memcmp(&old,&p,sizeof p)){
            printf("COUNTEREXAMPLE %s at=%llu rc=%d clock=%llu broken=%u stopped=%d\n",
                names[i],(unsigned long long)now,rc,(unsigned long long)p.clock,p.broken,s.stopped);
            problems++;
        }
    }
}
static void ownership(void){
    start();
    struct iq42_session other={.ui={.keys={.generation=t+1},.attachment=t+2}};
    assert(iq42_turn(&other,&bind,&api,IQ42_IDLE,0)==IQ4KO_OLD);
    tap(2,0);assert(emit(0)==1);
    int rc=q44_turn(&p,t,&q,&other,&bind,IQ42_CHANGE,1,100);
    printf("same_binding_second_session=%d shared_broken=%u original_stop=%d\n",rc,p.broken,s.stopped);
    if(p.broken)problems++;
    start();tap(2,0);
    assert(emit(0)==1 && change(0)==1 && emit(1)==1);
    busy=1;assert(change(2)==1 && !s.ui.keys.held && s.ui.dirty);
    busy=0;assert(consume(IQ42_IDLE,0,3)==0 && !s.ui.dirty);
    start();tap(2,0);
    assert(emit(0)==1 && change(0)==1);
    assert(q44_capture(&p,t,4,0,2)==Q44_RESYNC && emit(2)==1);
    busy=1;assert(change(2)==1 && !s.ui.keys.held && s.ui.dirty);
    busy=0;rc=consume(IQ42_IDLE,0,3);
    printf("broken_up_release_retry=%d dirty=%u held=%llu\n",rc,s.ui.dirty,(unsigned long long)s.ui.keys.held);
    if(s.ui.dirty)problems++;
    blocked(0,0);
    struct q44_input prior=p;
    assert(consume(3,1,100)==IQ4KO_BAD);
    assert(consume(IQ42_IDLE,1,100)==IQ4KO_BAD);
    assert(consume(IQ42_REPEAT,0,100)==IQ4KO_BAD);
    assert(consume(IQ42_CHANGE,0,100)==IQ4KO_BAD);
    assert(!memcmp(&prior,&p,sizeof p) && !s.stopped);
}
int main(void){
    age();held();stale();ownership();
    printf("checks=%u reentries_rejected=%u downs=%u ups=%u boundary_findings=%u\n",checks,rejected,downs,ups,problems);
    return problems != 0;
}
