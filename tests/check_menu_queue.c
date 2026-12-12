#include "queue.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef NDEBUG
#error assertions required
#endif
static struct q43_queue q;
static struct iq42_source source;
static struct iq42_session session;
static struct q43_target target;
static uint64_t key;
static int active,handled,idle_status,at_live,at_send,at_idle;
static unsigned delivered,reentries,counts[5],last;
enum action {NONE,POST_PARENT,POST_LIST,CLOSE,BLOCK};
static int step(unsigned frame){return q43_step(&q,q.ticket,&target,frame);}
static void nested(int action){
    assert(q.running);
    assert(q43_admit(&q,q.ticket,0)==Q43_RETRY && q43_admit(&q,q.ticket,1)==Q43_RETRY);
    assert(step(1)==Q43_RETRY && q43_open(&q,q.ticket+1,44,9)==Q43_RETRY);
    reentries++;
    if(action==POST_PARENT || action==POST_LIST){
        int rc=q43_post(&q,q.ticket,action==POST_PARENT?Q43_PARENT:Q43_LIST);
        assert(rc==Q43_COALESCED || rc==Q43_POSTED);
    }
    if(action==CLOSE){
        assert(q43_close(&q,q.ticket)==Q43_RETRY);
        assert(q43_post(&q,q.ticket,Q43_PARENT)==Q43_DEAD);
        assert(q43_open(&q,q.ticket+1,44,9)==Q43_RETRY);
    }
    if(action==BLOCK)source.drawing=1;
}
static int idle(const void *p){
    assert(p==&session);
    int a=at_idle; at_idle=NONE;
    nested(a);
    return idle_status;
}
static int live(void *p){
    assert(p==&session);
    int a=at_live; at_live=NONE;
    nested(a);
    return active;
}
static int send(void *p,unsigned ev){
    assert(p==&session && !q.closed && !session.ui.keys.held && !session.ui.dirty);
    assert(!source.drawing && !source.outer_depth && !key && !source.level);
    assert(ev==Q43_PARENT || ev==Q43_LIST || ev==Q43_FRAME);
    delivered++;last=ev;counts[ev]++;
    source.drawing=(ev==Q43_FRAME);
    nested(at_send);at_send=NONE;
    source.drawing=0;
    return handled;
}
static uintptr_t never(uintptr_t a,uintptr_t b,uintptr_t c,uintptr_t d,uintptr_t e,uintptr_t f,uintptr_t g,uintptr_t h){
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h;assert(0);return 0;
}
static const struct fl_api api={FL_MAGIC,FL_ABI,sizeof api,never};
static void attach(uint64_t ticket){
    active=handled=idle_status=1;
    key=0;at_live=at_send=at_idle=NONE;
    source=(struct iq42_source){.owner=&session,.generation=42,.attachment=7};
    session=(struct iq42_session){.ui={.keys.generation=42,.attachment=7},.api=&api,
        .binding={.source=&source,.owner=&session,.word=&key,.quiescent=idle}};
    target=(struct q43_target){ticket,&session,&session,live,send};
    assert(q43_open(&q,ticket,42,7)==Q43_POSTED);
}
static void start(void){memset(&q,0,sizeof q);attach(10);}
static void enqueue(unsigned e){assert(q43_post(&q,q.ticket,e)==Q43_POSTED);}
static void lifetimes(void){
    start();
    assert(q43_open(&q,11,1,1)==Q43_RETRY && q43_admit(&q,10,0)==Q43_POSTED);
    assert(q43_post(&q,10,Q43_FRAME)==Q43_INVALID && q43_post(&q,10,3)==Q43_INVALID);
    assert(q43_admit(&q,10,2)==Q43_INVALID && step(2)==Q43_INVALID);
    assert(q43_admit(NULL,1,0)==Q43_INVALID && q43_open(&q,0,2,3)==Q43_INVALID);
    for(int phase=0;phase<2;phase++){
        start(); enqueue(Q43_LIST);
        unsigned before=delivered;
        if(phase)at_send=CLOSE;else at_live=CLOSE;
        assert(step(0)==Q43_RETIRED && !q.running && !q.pending && q.closed);
        assert(delivered==before+(unsigned)phase);
        assert(q43_close(&q,10)==Q43_DEAD && q43_post(&q,10,Q43_LIST)==Q43_DEAD);
        assert(q43_admit(&q,10,1)==Q43_DEAD && step(1)==Q43_DEAD);
        assert(q43_open(&q,10,42,7)==Q43_STALE);
        struct q43_target stale=target;
        attach(11);enqueue(Q43_LIST);
        assert(q43_post(&q,10,Q43_PARENT)==Q43_STALE && q43_close(&q,10)==Q43_STALE);
        assert(q43_admit(&q,10,1)==Q43_STALE && q43_step(&q,11,&stale,1)==Q43_STALE);
        assert(q.pending==Q43_LIST && step(0)==Q43_SENT && step(1)==Q43_SENT);
    }
    assert(q43_close(&q,11)==Q43_RETIRED);
    attach(UINT64_MAX);
    assert(q43_close(&q,UINT64_MAX)==Q43_RETIRED && q43_open(&q,1,42,7)==Q43_STALE);
    for(int i=0;i<7;i++){
        start();enqueue(Q43_PARENT);
        switch(i){
            case 0:session.ui.keys.generation++;break;
            case 1:session.ui.attachment++;break;
            case 2:source.generation++;break;
            case 3:source.attachment++;break;
            case 4:source.owner=&q;break;
            case 5:session.stopped=SM_OWNER;break;
            case 6:active=-1;break;
        }
        unsigned before=delivered;
        assert(step(1)==Q43_RETIRED && q.closed && !q.pending && before==delivered);
    }
    start();enqueue(Q43_PARENT);handled=-1;
    assert(step(1)==Q43_FAULT && q.closed && !q.pending);
}
static void pressure(void){
    start();
    unsigned begin=delivered;
    for(int i=0;i<256;i++){
        enqueue(Q43_LIST);assert(q43_post(&q,10,Q43_LIST)==Q43_COALESCED);
        assert(q43_admit(&q,10,0)==Q43_RETRY && q43_admit(&q,10,1)==Q43_POSTED);
        at_live=POST_PARENT;
        assert(step(0)==Q43_SENT && last==Q43_PARENT);
        handled=0;
        assert(step(0)==Q43_RETRY && q.pending==Q43_LIST);
        handled=1;
        assert(step(0)==Q43_SENT && q.pending==Q43_FRAME);
        assert(q43_admit(&q,10,0)==Q43_RETRY && q43_admit(&q,10,1)==Q43_POSTED);
        assert(step(0)==Q43_IDLE);
        at_send=POST_LIST;
        assert(step(1)==Q43_SENT && last==Q43_FRAME && q.pending==Q43_LIST);
        at_send=POST_LIST;
        assert(step(1)==Q43_SENT && q.pending==(Q43_FRAME|Q43_LIST));
        assert(step(1)==Q43_SENT && last==Q43_LIST);
        assert(step(1)==Q43_SENT && last==Q43_FRAME && !q.pending);
    }
    assert(delivered==begin+7*256);
    for(int i=0;i<11;i++){
        start();enqueue(Q43_LIST);begin=delivered;
        switch(i){
            case 0:session.ui.active=1;break;
            case 1:session.running=1;break;
            case 2:session.ui.dirty=1;break;
            case 3:session.ui.keys.held=1;break;
            case 4:session.ui.keys.busy=1;break;
            case 5:source.drawing=1;break;
            case 6:source.outer_depth=1;break;
            case 7:source.level=1;source.stamp=1;break;
            case 8:key=1;break;
            case 9:active=0;break;
            case 10:at_live=BLOCK;break;
        }
        assert(step(1)==Q43_RETRY && begin==delivered && q.pending==Q43_LIST);
    }
}
static void edge_cases(void){
    for(int k=0;k<5;k++){
        start();enqueue(Q43_LIST);
        unsigned before=delivered;
        switch(k){
          case 0:session.binding.quiescent=NULL;break;
          case 1:source.stamp=2;break;
          case 2:source.stamp=6;session.down_stamp=3;break;
          case 3:source.stamp=0;session.down_stamp=UINT64_MAX;break;
          case 4:at_idle=CLOSE;break;
        }
        assert(step(1)==Q43_RETIRED && q.closed && !q.pending && delivered==before);
    }
    start();enqueue(Q43_LIST);source.stamp=14;session.down_stamp=13;
    at_idle=BLOCK;
    assert(step(1)==Q43_RETRY && q.pending==Q43_LIST);
    source.drawing=0;
    idle_status=0;
    assert(step(1)==Q43_RETRY && q.pending==Q43_LIST);
    idle_status=1;
    at_idle=POST_PARENT;
    assert(step(0)==Q43_SENT && last==Q43_PARENT && q.pending==Q43_LIST);
    assert(step(1)==Q43_SENT && step(1)==Q43_SENT && !q.pending);
    /* A producer must ask before mutation. Violating that contract stalls both paths. */
    start();enqueue(Q43_LIST);
    assert(q43_admit(&q,10,0)==Q43_RETRY && !source.level);
    source.level=key=1;source.stamp=1;
    for(unsigned i=0;i<4;i++) assert(step(1)==Q43_RETRY && q43_admit(&q,10,0)==Q43_RETRY);
    assert(q43_close(&q,10)==Q43_RETIRED);
}
/* Independent model: no queue bit arithmetic or callback implementation. */
struct model {int parent,list,frame;unsigned previous;};
static uint32_t state=0x174203af;
static uint32_t draw(void){
    state^=state<<13;
    state^=state>>17;
    state^=state<<5;
    return state;
}
static void compare(struct model m){
    assert(!q.running && !q.closed && q.last==m.previous);
    assert(q.pending==(unsigned)(m.parent+2*m.list+4*m.frame));
    assert(q43_admit(&q,q.ticket,0)==((m.parent||m.list||m.frame)?Q43_RETRY:Q43_POSTED));
    assert(q43_admit(&q,q.ticket,1)==Q43_POSTED);
}
static void mixed(void){
    struct model m={0};start();
    unsigned rebuilds=0,retries=0,coalesced=0,frames=0;
    for(unsigned n=0;n<100000;n++){
        uint32_t r=draw();
        int op=r%20;
        if(op<8){
            int *slot=(op<4)?&m.parent:&m.list;
            int expect=*slot?Q43_COALESCED:Q43_POSTED;
            coalesced+=*slot;
            assert(q43_post(&q,q.ticket,op<4?Q43_PARENT:Q43_LIST)==expect);
            *slot=1;
        }else if(op==8){
            uint64_t old=q.ticket;
            assert(q43_close(&q,old)==Q43_RETIRED);
            attach(old+1);
            assert(q43_post(&q,old,Q43_LIST)==Q43_STALE);
            m=(struct model){0};
            rebuilds++;
        }else{
            unsigned frame=(r>>7)&1, prev=delivered;
            active=((r>>9)&7)!=0;
            idle_status=((r>>12)&7)!=0;
            source.drawing=((r>>15)&7)==0;
            handled=((r>>18)&3)!=0;
            at_send=(r>>20)%3;
            int *slot=m.parent?&m.parent:m.list?&m.list:m.frame&&frame?&m.frame:NULL;
            int expect=Q43_IDLE;
            if(slot){
                if(!active || !idle_status || source.drawing)expect=Q43_RETRY;
                else{
                    m.previous=slot==&m.parent?Q43_PARENT:slot==&m.list?Q43_LIST:Q43_FRAME;
                    *slot=!handled;
                    if(handled && m.previous==Q43_LIST)m.frame=1;
                    if(at_send==POST_PARENT)m.parent=1;
                    if(at_send==POST_LIST)m.list=1;
                    expect=handled?Q43_SENT:Q43_RETRY;
                    frames+=handled && m.previous==Q43_FRAME;
                    prev++;
                }
            }
            retries+=expect==Q43_RETRY;
            assert(step(frame)==expect && delivered==prev);
            at_send=NONE;
        }
        compare(m);
    }
    assert(frames && coalesced && rebuilds && retries);
    printf("random=100000 rebuilds=%u retries=%u coalesced=%u handled_frames=%u\n",rebuilds,retries,coalesced,frames);
}
int main(void){
    lifetimes();pressure();edge_cases();mixed();
    printf("PASS same_ticket_cycles=256 callback_checks=%u invocations=%u parent=%u list=%u frame=%u\n",
            reentries,delivered,counts[1],counts[2],counts[4]);
    return 0;
}
