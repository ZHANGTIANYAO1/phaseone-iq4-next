/* In-process synthetic service. No loader, host application or external data. */
#include <assert.h>
#include <stdio.h>
#include "menu45_module/ui45.h"
#ifdef NDEBUG
#error Assertions must remain enabled in this test
#endif

/* Distinct results make swapped slots visible. None of the callbacks use a
 * queue, expose an address to another process or retain a borrowed argument. */
#define IGNORE(x) ((void)(x))
static int open_q(struct q44_queue *q,uint64_t t,uint64_t g,uint64_t a){
    IGNORE(q); IGNORE(t); IGNORE(g); IGNORE(a); return 1;
}
static int start_q(struct q44_input *i,uint64_t t,uint64_t age){
    IGNORE(i); IGNORE(t); IGNORE(age); return 2;
}
static int capture_q(struct q44_input *i,uint64_t t,uint64_t s,uint64_t l,uint64_t n){
    IGNORE(i); IGNORE(t); IGNORE(s); IGNORE(l); IGNORE(n); return 3;
}
static int emit_q(struct q44_input *i,uint64_t t,struct q44_queue *q,
                  const struct iq42_session *s,struct iq42_source *src,uint64_t n){
    IGNORE(i); IGNORE(t); IGNORE(q); IGNORE(s); IGNORE(src); IGNORE(n); return 4;
}
static int turn_q(struct q44_input *i,uint64_t t,const struct q44_queue *q,
                  struct iq42_session *s,const struct iq42_binding *b,unsigned k,
                  uint64_t stamp,uint64_t n){
    IGNORE(i); IGNORE(t); IGNORE(q); IGNORE(s); IGNORE(b); IGNORE(k);
    IGNORE(stamp); IGNORE(n); return 5;
}
static int post_q(struct q44_queue *q,uint64_t t,unsigned k){
    IGNORE(q); IGNORE(t); IGNORE(k); return 6;
}
static int step_q(struct q44_queue *q,uint64_t t,const struct q43_target *x,unsigned n){
    IGNORE(q); IGNORE(t); IGNORE(x); IGNORE(n); return 7;
}
static int close_q(struct q43_queue *q,uint64_t t){
    IGNORE(q); IGNORE(t); return 8;
}
static int admit_q(const struct q43_queue *q,uint64_t t,unsigned back){
    IGNORE(q); IGNORE(t); IGNORE(back); return 9;
}
static int ack_q(struct iq42_session *s,const struct iq42_binding *b,
                 const struct fl_api *a,unsigned observed){
    IGNORE(s); IGNORE(b); IGNORE(a); IGNORE(observed); return 10;
}
static int bind_q(struct iq42_session *s,const struct iq42_binding *b,const struct fl_api *a){
    IGNORE(s); IGNORE(b); IGNORE(a); return 11;
}
static const struct iq45_ui full={
    IQ45_UI_VERSION,sizeof(struct iq45_ui),sizeof(struct q44_queue),sizeof(struct q44_input),
    sizeof(struct iq42_session),sizeof(struct iq42_source),sizeof(struct iq42_binding),
    sizeof(struct q43_target),open_q,start_q,capture_q,emit_q,turn_q,post_q,step_q,
    close_q,admit_q,ack_q,bind_q
};
static struct iq45_ui reply;
static const struct iq45_ui *published,*table;
static unsigned calls,failures;
static int status;
static const uint64_t attachment=UINT64_C(0x100000002);

static uintptr_t invoke(uintptr_t op,uintptr_t data,uintptr_t size,uintptr_t a,
                        uintptr_t b,uintptr_t c,uintptr_t d,uintptr_t e){
    ++calls;
    assert(op==IQ45_GET_UI && data && size==sizeof(struct iq45_query));
    assert(!a && !b && !c && !d && !e);
    struct iq45_query *q=(struct iq45_query *)data;
    assert(q->abi==SM_ABI && q->bytes==size && q->version==IQ45_UI_VERSION);
    assert(q->table_bytes==sizeof full && !q->result);
    if(q->attachment!=attachment)return (uintptr_t)(intptr_t)SM_GENERATION;
    q->result=published;
    return (uintptr_t)(intptr_t)status;
}
static const struct fl_api api={FL_MAGIC,FL_ABI,sizeof(struct fl_api),invoke};
static void reject(const struct fl_api *service,uint64_t id,int rc,unsigned invoked){
    /* Every failure follows a successful lookup. An old pointer is unsafe. */
    const struct iq45_ui *next=published;
    int result=status;
    published=&full;status=SM_OK;
    assert(iq45_acquire(&api,attachment,&table)==SM_OK && table==&full);
    published=next;status=result;
    unsigned before=calls;
    assert(iq45_acquire(service,id,&table)==rc);
    assert(!table && calls==before+invoked);
    ++failures;
}
int main(void){
    assert(iq45_valid(&full) && !iq45_valid(NULL));
    assert(iq45_acquire(&api,attachment,NULL)==SM_INVALID && !calls);
    reject(NULL,attachment,SM_INVALID,0);
    reject(&api,0,SM_INVALID,0);
    struct fl_api bad;
#define BAD_API(field,value) do { bad=api; bad.field=(value); reject(&bad,attachment,SM_INVALID,0); } while(0)
    BAD_API(magic,FL_MAGIC^1u);
    BAD_API(abi,FL_ABI-1); BAD_API(abi,FL_ABI+1);
    BAD_API(bytes,sizeof api-1); BAD_API(bytes,sizeof api+1);
    BAD_API(invoke,NULL);
    reject(&api,attachment+1,SM_GENERATION,1);
    status=SM_UNAVAILABLE; /* old service without the optional operation */
    reject(&api,attachment,SM_UNAVAILABLE,1);
    published=&full;status=SM_BUSY; /* a populated reply cannot override an error */
    reject(&api,attachment,SM_BUSY,1);
    published=NULL;status=SM_OK;
    reject(&api,attachment,SM_PROFILE,1);
    published=&reply;
#define BAD_TABLE(field,value) do { reply=full; reply.field=(value); assert(!iq45_valid(&reply)); \
                                  reject(&api,attachment,SM_PROFILE,1); } while(0)
#define LIMIT(field) do { BAD_TABLE(field,full.field-1); BAD_TABLE(field,full.field+1); } while(0)
    LIMIT(version); LIMIT(bytes); LIMIT(queue_bytes); LIMIT(input_bytes);
    LIMIT(session_bytes); LIMIT(source_bytes); LIMIT(binding_bytes); LIMIT(target_bytes);
    BAD_TABLE(open,NULL); BAD_TABLE(start,NULL); BAD_TABLE(capture,NULL);
    BAD_TABLE(emit,NULL); BAD_TABLE(turn,NULL); BAD_TABLE(post,NULL); BAD_TABLE(step,NULL);
    BAD_TABLE(close,NULL); BAD_TABLE(admit,NULL); BAD_TABLE(ack,NULL); BAD_TABLE(bind,NULL);
    reply=full;
    assert(iq45_acquire(&api,attachment,&table)==SM_OK && table==&reply);
    assert(table->open(NULL,0,0,0)==1 && table->start(NULL,0,0)==2);
    assert(table->capture(NULL,0,0,0,0)==3 && table->emit(NULL,0,NULL,NULL,NULL,0)==4);
    assert(table->turn(NULL,0,NULL,NULL,NULL,0,0,0)==5 && table->post(NULL,0,0)==6);
    assert(table->step(NULL,0,NULL,0)==7 && table->close(NULL,0)==8);
    assert(table->admit(NULL,0,0)==9 && table->ack(NULL,NULL,NULL,0)==10);
    assert(table->bind(NULL,NULL,NULL)==11);
    struct iq44_state locale={0,IQ44_ZH,IQ44_CJK_SC};
    assert(iq44_profile(&locale)==IQ44_DEFAULT);
    locale.sequence=1;
    assert(iq44_profile(&locale)==IQ44_ZH);
    locale.face=0;
    assert(iq44_profile(&locale)==IQ44_EN);
    locale.face=IQ44_CJK_SC;locale.language=IQ44_EN;
    assert(iq44_profile(&locale)==IQ44_EN);
    locale.language=UINT32_MAX;
    assert(iq44_profile(&locale)==IQ44_EN);
    assert(failures==39);
    printf("ui45 callbacks=11 stale_pointer_checks=%u calls=%u\n",failures,calls);
    return 0;
}
