#include "menu44_stream/stream.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef NDEBUG
#error Assertions must be on
#endif
static struct q44_queue q;
static struct q44_input p;
static struct iq42_session s;
static struct iq42_source src;
static struct iq42_binding binding;
static int key,timer,owner,mode,attempt,busy;
static uint64_t ticket;
static unsigned delivered[5],nested,downs,ups,emitted;
static uintptr_t invoke(uintptr_t op,uintptr_t req,uintptr_t size,uintptr_t a,
                        uintptr_t b,uintptr_t c,uintptr_t d,uintptr_t e){
    assert(op==IQ4_TURN40 && req && size==sizeof(struct iq4_turn40) && !(a|b|c|d|e));
    if(busy)return (uintptr_t)(intptr_t)SM_BUSY;
    return SM_OK;
}
static const struct fl_api api={FL_MAGIC,FL_ABI,sizeof api,invoke};
static int quiet(const void *p){assert(p==&owner);return 1;}
static int live(void *p){return quiet(p);}
static struct q43_target target;
static int step(int tick){return q44_step(&q,ticket,&target,tick);}
static int send(void *ctx,unsigned event){
    assert(ctx==&owner && q.current.running);
    assert(step(1)==Q43_RETRY);
    ++nested;
    if(mode==1){
        assert(q44_post(&q,ticket,Q43_PARENT)>0);
        if(event==Q43_PARENT)assert(q44_post(&q,ticket,Q43_LIST)>0);
        if(++attempt%3!=0)return 0;
    }
    if(mode==2){
        assert(q44_post(&q,ticket,Q43_LIST)>0);
        assert(q43_close(&q.current,ticket)==Q43_RETRY);
        assert(q44_post(&q,ticket,Q43_PARENT)==Q43_DEAD);
    }
    if(mode==3 && event==Q43_PARENT)assert(q44_post(&q,ticket,Q43_LIST)>0);
    ++delivered[event];
    return 1;
}
static void interpret(void *ctx,void *event){
    assert(ctx==&owner && event==&key && s.running);
    if(p.word)++downs;else ++ups;
}
static int turn(void){return iq42_turn(&s,&binding,&api,IQ42_CHANGE,src.stamp);}
static void start(int testmode){
    q=(struct q44_queue){0};p=(struct q44_input){0};
    mode=testmode;attempt=0;ticket++;
    uint64_t gen=ticket+10,attach=ticket+30;
    assert(q44_open(&q,ticket,gen,attach)==Q43_POSTED);
    assert(q44_start(&p,ticket,20)==Q43_POSTED);
    s=(struct iq42_session){.ui={.keys={.generation=gen},.attachment=attach}};
    src=(struct iq42_source){gen,attach,0,0,&owner,0,0};
    binding=(struct iq42_binding){&src,&p.word,&owner,&key,&timer,interpret,quiet};
    assert(iq42_turn(&s,&binding,&api,IQ42_IDLE,0)==IQ4KO_OLD);
    target=(struct q43_target){ticket,&s,&owner,live,send};
}
static int emit(uint64_t now){
    struct iq42_source old=src;
    uint64_t word=p.word;unsigned count=p.count,head=p.head;
    int rc=q44_emit(&p,ticket,&q,&s,&src,now);
    if(rc==Q43_POSTED){emitted++;assert(old.stamp+1==src.stamp && p.word==src.level);}
    else {
        assert(!memcmp(&src,&old,sizeof old) && word==p.word);
        if(rc==Q43_RETRY)assert(count==p.count && head==p.head);
    }
    return rc;
}
static void edge(uint64_t level,uint64_t now){
    assert(q44_capture(&p,ticket,p.serial+1,level,now)==Q43_POSTED);
}
static void tap(uint64_t level,uint64_t now){edge(level,now);edge(0,now);}
static void take(uint64_t level,uint64_t now){
    assert(emit(now)==Q43_POSTED && p.word==level);
    assert(turn()==IQ4KO_SENT);
}
static void fairness(void){
    start(1);
    assert(q44_post(&q,ticket,Q43_PARENT)==Q43_POSTED);
    for(unsigned i=0;i<1000;i++){
        for(unsigned e=1;e<=4;e*=2){
            if(e==4)assert(step(0)==Q43_IDLE);
            assert(step(1)==Q43_RETRY && step(1)==Q43_RETRY);
            assert(step(1)==Q43_SENT && q.current.last==e);
        }
        assert(q.later && !q.stage && !q.current.pending);
        tap(2,i);
        take(2,i);
        assert(step(1)==Q43_RETRY);
        take(0,i);
    }
    assert(delivered[1]==1000 && delivered[2]==1000 && delivered[4]==1000 && nested==9000);
    printf("fair_frames=%u nested_rejected=%u interleaved_taps=%u\n",delivered[4],nested,ups);
}
static void queue_checks(void){
    start(2);assert(q44_post(&q,ticket,Q43_PARENT)==1);
    assert(step(1)==Q43_RETIRED && !q.later && !q.stage && q.current.closed);
    assert(step(1)==Q43_DEAD && emit(0)==Q43_DEAD);
    start(0);assert(q44_post(&q,ticket,Q43_PARENT)==1);
    assert(step(0)==Q43_SENT);tap(2,0);int rc=step(1);
    assert(rc==Q44_NO_LIST && !q.stage); int regular=emit(0);assert(regular==1 && turn()==1);take(0,0);tap(1,0);take(1,0);take(0,0);
    printf("no_list_result=%d ordinary=%d cancelled_by_back=%u\n",rc,regular,p.cancelled);
    start(0);tap(2,0);edge(4,1);edge(0,1);
    assert(emit(21)==Q44_EXPIRED && p.count==2);
    take(4,21);take(0,21);
    edge(2,22);
    for(int i=0;i<10;i++)assert(emit(50)==Q44_EXPIRED && p.count==1);
    edge(0,50);assert(emit(50)==Q44_EXPIRED && !p.count);
    start(0);tap(2,0);
    assert(emit(1)==Q43_POSTED);
    tap(4,2);tap(8,3);tap(1,4);
    assert(p.cancelled==2 && p.count==3 && emit(5)==Q43_RETRY);
    assert(turn()==IQ4KO_SENT);take(0,100);
    assert(emit(100)==Q44_EXPIRED && !p.count && !p.word);
    for(int i=0;i<3000;i++){
        tap(2,100+i);tap(4,100+i);tap(1,100+i);
        take(1,100+i);take(0,100+i);
    }
    assert(p.cancelled==6002 && !p.count);
    printf("cancelled=%u word=%llu count=%u\n",p.cancelled,(unsigned long long)p.word,p.count);
}
static void stale(void){
    for(int bad=0;bad<4;bad++){
        start(0);tap(2,0);
        if(bad==0)src.owner=&timer;
        if(bad==1)s.ui.keys.generation++;
        if(bad==2)src.attachment++;
        if(bad==3)s.ui.attachment++;
        int rc=emit(21);
        assert(rc==Q43_STALE && p.count==2 && !p.clock);
        printf("stale_%d_result=%d remaining=%u clock=%llu\n",bad,rc,p.count,(unsigned long long)p.clock);
    }
    start(0);tap(2,10);src.generation++;
    int rc=emit(9);assert(rc==Q43_STALE && !p.broken);printf("stale_rewind_result=%d broken=%u\n",rc,p.broken);
    start(0);tap(2,0);take(2,0);
    assert(q44_capture(&p,ticket,4,0,1)==Q44_RESYNC);
    rc=emit(2);printf("gap_emit=%d held=%llu release_in_ring=%d\n",rc,(unsigned long long)s.ui.keys.held,p.count && !p.ring[p.head].level);
    assert(rc==1 && turn()==1 && emit(3)==Q44_RESYNC && !s.ui.keys.held);
    start(0);tap(2,0);take(2,0);
    for(unsigned i=0;i<7;i++)edge(i%2?0:4,1);
    assert(q44_capture(&p,ticket,p.serial+1,0,1)==Q44_RESYNC);
    rc=emit(2);printf("overflow_emit=%d held=%llu release_in_ring=%d\n",rc,(unsigned long long)s.ui.keys.held,p.count && !p.ring[p.head].level);
    assert(rc==1 && turn()==1 && emit(3)==Q44_RESYNC && !s.ui.keys.held);
    start(0);tap(2,0);assert(emit(0)==1);
    assert(q44_capture(&p,ticket,4,0,1)==Q44_RESYNC);
    assert(emit(2)==Q43_RETRY && turn()==1 && emit(3)==1 && turn()==1);
    assert(emit(4)==Q44_RESYNC && !s.ui.keys.held);
    start(0);edge(2,0);take(2,0);
    assert(q44_capture(&p,ticket,3,0,1)==Q44_RESYNC);
    assert(emit(2)==Q44_RESYNC && p.word==2 && s.ui.keys.held==2);
    printf("missing_release_preserved=1 (requires retirement)\n");
}
static void stall(void){
    start(0);tap(2,0);
    assert(emit(0)==Q43_POSTED);
    unsigned before=downs;
    busy=1;
    assert(turn()==IQ4KO_BUSY && !s.ui.keys.held && downs==before);
    assert(emit(500)==Q43_RETRY && p.word==2 && p.count==1);
    busy=0;
    assert(turn()==IQ4KO_SENT && downs==before+1);
    take(0,500);
    printf("already_published_busy_at_0_retry_delivered_at_500=1 max_age=20\n");
    start(0);tap(2,0);
    assert(emit(0)==Q43_POSTED);
    busy=1;
    assert(turn()==IQ4KO_BUSY);
    tap(1,1);
    assert(p.cancelled==0 && p.count==3 && emit(1)==Q43_RETRY);
    busy=0;
    assert(turn()==IQ4KO_SENT && p.word==2);
    take(0,1);take(1,1);take(0,1);
    printf("back_cannot_cancel_already_published_down=1\n");
}
int main(void){
    fairness();queue_checks();stall();stale();
    printf("total_posted=%u downs=%u ups=%u\n",emitted,downs,ups);
}
