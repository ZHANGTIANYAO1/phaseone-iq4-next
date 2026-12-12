#include "xf54.h"

static int stop(struct x54_gate *s,int why){
    s->active=s->consumed=0;
    s->lens=s->begin=s->last_trial_end=0;
    return why;
}
static struct x54_ticket ticket(const struct x54_gate *s){
    return (struct x54_ticket){s->session,s->clock,s->lens,s->generation};
}
int x54_observe(struct x54_gate *s,const struct x54_observation *o,struct x54_ticket *out){
    if(out)*out=(struct x54_ticket){0};
    if(!s)return X54_INPUT;
    if(!out || !o)return stop(s,X54_INPUT);
    /* Preserve the current observation's failure without inventing a session. */
    int reason=X54_OK;
    if(o->sync>X54_YES || o->pip_sleep>X54_YES || o->available>X54_YES ||
       o->continuous>X54_YES || o->restart>1)reason=X54_INPUT;
    else if(o->sync!=X54_YES)reason=X54_SYNC;
    else if(o->pip_sleep!=X54_NO)reason=X54_PIP;
    else if(o->model!=64)reason=X54_MODEL;
    else if(o->available!=X54_YES || !o->lens)reason=X54_IDENTITY;
    else if(o->continuous!=X54_YES || o->coverage.hi==o->coverage.lo)reason=X54_DISCRETE;
    if(!o->session || !o->clock || o->coverage.hi<o->coverage.lo)
        return stop(s,reason?reason:X54_INPUT);
    int same=s->session==o->session;
    if(o->session<s->session || (same && (s->clock!=o->clock || o->coverage.lo<=s->end)))
        return stop(s,X54_ORDER);
    /* Consecutive discrete ns alone never establish coverage. Each entire
     * span needs independent evidence, including on continued sessions. */
    int join=same && s->active && !o->restart && s->lens==o->lens &&
             o->coverage.lo-s->end==1;
    s->session=o->session;s->clock=o->clock;s->end=o->coverage.hi;
    if(reason)return stop(s,reason);
    if(!join){
        if(s->generation==UINT64_MAX)return stop(s,X54_EXHAUSTED);
        ++s->generation;
        s->begin=o->coverage.lo;s->lens=o->lens;s->active=1;
        s->consumed=0;s->last_trial_end=0;
    }
    *out=ticket(s);
    return X54_OK;
}
static int within(const struct x54_gate *s,struct x54_span w){
    return w.lo>=s->begin && w.lo<=w.hi && w.hi<=s->end;
}
static int has(unsigned mask,unsigned bits){return (mask&bits)==bits;}
int x54_admit(struct x54_gate *s,const struct x54_attempt *a,struct x54_result *r){
    if(!r)return X54_INPUT;
    *r=(struct x54_result){0};
    if(!s || !a)return X54_INPUT;
    if(!s->active || a->ticket.session!=s->session || a->ticket.clock!=s->clock ||
       a->ticket.lens!=s->lens || a->ticket.generation!=s->generation)return X54_STALE;
    unsigned e=a->evidence;
    if((e&~511u) || has(e,X54_FAILURE|X54_LOCK))return X54_INPUT;
    if(!(e&X54_HALF))return X54_NO_TRIAL;
    if(!within(s,a->half))return X54_SPAN;
    if(s->consumed && a->half.lo<=s->last_trial_end)return X54_ORDER;
    uint64_t end=a->half.hi;
    /* The common attempt must not straddle a break. Auxiliary position
     * coverage can fail independently of the original timing. */
    const struct x54_span *spans[]={&a->lock,&a->release,&a->light,&a->terminal};
    const unsigned flags[]={X54_LOCK,X54_RELEASE,X54_LIGHT,X54_FAILURE};
    for(unsigned i=0;i<4;i++)if(e&flags[i]){
        if(!within(s,*spans[i]) || spans[i]->lo<=a->half.hi)return X54_SPAN;
        if(end<spans[i]->hi)end=spans[i]->hi;
    }
    unsigned shutter=has(e,X54_RELEASE|X54_LIGHT) && a->release.hi<a->light.lo;
    if(!(e&(X54_LOCK|X54_FAILURE)) && !shutter)return X54_NO_TRIAL;
    unsigned first=!s->consumed;
    uint64_t previous_end=s->last_trial_end;
    s->consumed=1;s->last_trial_end=end;
    r->ticket=ticket(s);
    if(first)return X54_FIRST;
    unsigned valid[X54_COUNT]={
        !!(e&X54_LOCK),shutter && (e&X54_IMAGE),
        shutter && has(e,X54_LOCK|X54_CALIBRATED|X54_BIDIRECTIONAL|X54_SETTLED) &&
            a->lock.hi<a->release.lo && within(s,a->position) && a->position.lo>previous_end &&
            a->position.lo<a->half.lo && a->position.hi==end,
        shutter
    };
    for(unsigned i=0;i<X54_COUNT;i++)if(valid[i] && a->group[i]){
        r->group[i]=a->group[i];
        r->eligible|=1u<<i;
    }
    return X54_OK;
}
