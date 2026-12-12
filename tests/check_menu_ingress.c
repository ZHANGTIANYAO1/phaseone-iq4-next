#include "ingress.h"
#include <stdio.h>
#include <assert.h>
#include <string.h>
#ifdef NDEBUG
#error Assertions required
#endif
static struct q43_queue q;
static struct iq42_session s;
static struct iq42_source src;
static struct iq42_binding binding;
static int key,timer,owner,nested;
static uint64_t synthetic;
static unsigned attempts,retries,posted,delivery,repeat,releases,downs;
static int submit(uint64_t ticket,struct iq42_source *v,uint64_t stamp,uint64_t level,int expect){
    struct iq42_source before=*v;
    uint64_t old=synthetic;
    struct q43_queue saved=q;
    int result=q43_ingress(&q,ticket,&s,v,stamp,level);
    assert(result==expect && synthetic==old && !memcmp(&saved,&q,sizeof q));
    if(result==Q43_POSTED){
        assert(v->stamp==before.stamp+1 && v->level==level);
        synthetic=level;
        posted++;
    }else{
        assert(!memcmp(v,&before,sizeof before));
        retries+=result==Q43_RETRY;
    }
    attempts++;
    return result;
}
#define edge(l,r) submit(q.ticket,&src,src.stamp,(l),(r))
static uintptr_t invoke(uintptr_t op,uintptr_t req,uintptr_t size,uintptr_t a,
                        uintptr_t b,uintptr_t c,uintptr_t d,uintptr_t e){
    assert(op==IQ4_TURN40 && req && size==sizeof(struct iq4_turn40) && !(a|b|c|d|e));
    return SM_OK;
}
static const struct fl_api api={FL_MAGIC,FL_ABI,sizeof api,invoke};
static int quiet(const void *p){assert(p==&owner);return 1;}
static int live(void *p){return quiet(p);}
static int send(void *p,unsigned event){
    assert(p==&owner && q.running);
    edge(1,Q43_RETRY);
    edge(2,Q43_RETRY);
    if(event==Q43_PARENT) assert(q43_post(&q,q.ticket,Q43_LIST)==Q43_POSTED);
    delivery++;
    return 1;
}
static int step(unsigned tick){
    struct q43_target t={q.ticket,&s,&owner,live,send};
    return q43_step(&q,q.ticket,&t,tick);
}
static void interpret(void *p,void *event){
    assert(p==&owner && s.running);
    if(event==&timer){repeat++;return;}
    assert(event==&key);
    if(synthetic){
        downs++;
        if(nested){
            assert(q43_post(&q,q.ticket,Q43_PARENT)==Q43_POSTED);
            edge(0,Q43_POSTED);
            edge(1,Q43_RETRY);
        }
    }else{
        releases++;
        edge(1,Q43_RETRY);
    }
}
static int turn(unsigned kind,uint64_t stamp){
    return iq42_turn(&s,&binding,&api,kind,stamp);
}
static void open_view(uint64_t ticket){
    uint64_t gen=ticket+3,attach=ticket+8;
    assert(q43_open(&q,ticket,gen,attach)==Q43_POSTED);
    s=(struct iq42_session){.ui={.keys={.generation=gen},.attachment=attach}};
    src=(struct iq42_source){gen,attach,0,0,&owner,0,0};
    binding=(struct iq42_binding){&src,&synthetic,&owner,&key,&timer,interpret,quiet};
    edge(2,Q43_INVALID);
    assert(turn(IQ42_IDLE,0)==IQ4KO_OLD);
}
static void drain(void){
    for(unsigned e=1;e<=4;e*=2){
        assert(q.pending==e);
        edge(2,Q43_RETRY);
        if(e==4)assert(step(0)==Q43_IDLE);
        assert(step(e==4)==Q43_SENT);
    }
    assert(!q.pending);
}
int main(void){
    open_view(1);
    struct iq42_source fake=src;
    submit(1,&fake,0,2,Q43_STALE);
    submit(1,&src,1,2,Q43_STALE);
    edge(3,Q43_INVALID);
    src.owner=&timer;edge(1,Q43_STALE);src.owner=&owner;
    src.generation++;edge(1,Q43_STALE);src.generation--;
    src.attachment++;edge(1,Q43_STALE);src.attachment--;
    synthetic=1;edge(1,Q43_INVALID);synthetic=0;
    src.drawing=1;edge(1,Q43_RETRY);src.drawing=0;
    src.outer_depth=1;edge(1,Q43_RETRY);src.outer_depth=0;
    s.stopped=-1;edge(1,Q43_DEAD);s.stopped=0;
    for(unsigned i=0;i<1000;i++){
        edge(2,Q43_POSTED);
        edge(2,Q43_IDLE);
        edge(0,Q43_RETRY);
        assert(turn(IQ42_CHANGE,src.stamp)==IQ4KO_SENT);
        assert(q43_post(&q,q.ticket,Q43_PARENT)==Q43_POSTED);
        assert(step(1)==Q43_RETRY);
        assert(turn(IQ42_REPEAT,s.down_stamp)==IQ4KO_SENT);
        edge(0,Q43_POSTED);
        edge(1,Q43_RETRY);
        if(i%2)assert(turn(IQ42_REPEAT,s.down_stamp)==IQ4KO_DRAINED);
        else assert(turn(IQ42_CHANGE,src.stamp)==IQ4KO_SENT);
        assert(turn(IQ42_REPEAT,s.down_stamp)==IQ4KO_OLD);
        drain();
    }
    nested=1;
    edge(2,Q43_POSTED);
    assert(turn(IQ42_CHANGE,src.stamp)==IQ4KO_DRAINED);
    nested=0;
    assert(q.pending==Q43_PARENT);
    edge(2,Q43_RETRY);
    edge(1,Q43_POSTED);
    assert(turn(IQ42_CHANGE,src.stamp)==IQ4KO_SENT);
    edge(0,Q43_POSTED);
    assert(turn(IQ42_CHANGE,src.stamp)==IQ4KO_SENT);
    assert(q43_close(&q,1)==Q43_RETIRED);
    edge(2,Q43_DEAD);
    struct iq42_source old=src;
    open_view(2);
    submit(1,&src,0,2,Q43_STALE);
    submit(2,&old,old.stamp,2,Q43_STALE);
    edge(2,Q43_POSTED);
    assert(turn(IQ42_CHANGE,src.stamp)==IQ4KO_SENT);
    edge(0,Q43_POSTED);
    assert(turn(IQ42_CHANGE,src.stamp)==IQ4KO_SENT);
    assert(releases==downs && downs==1003 && repeat==1000 && delivery==3000 && posted==2006);
    printf("{\"attempts\":%u,\"retry_unchanged\":%u,\"published\":%u,\"deliveries\":%u,\"downs\":%u,\"releases\":%u,\"repeats\":%u,\"hardware\":false}\n",
            attempts,retries,posted,delivery,downs,releases,repeat);
}
