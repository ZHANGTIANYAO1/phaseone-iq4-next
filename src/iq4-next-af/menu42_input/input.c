#include "input.h"

struct live {
    struct iq42_session *s;
    const struct iq42_binding *b;
    struct iq4ko_event current;
};

/* Pin callback and event identity once, independently of the producer's
 * current-owner check. All resources belong to a single UI lifetime. */
static int same_binding(const struct iq42_session *s,const struct iq42_binding *b) {
    const struct iq42_binding *old=&s->binding;
    return old->source==b->source && old->owner==b->owner && old->word==b->word &&
           old->timer==b->timer && old->key==b->key && old->interpret==b->interpret &&
           old->quiescent==b->quiescent;
}

static int valid(struct iq42_session *s,const struct iq42_binding *b,const struct fl_api *a) {
    if (!s || !b || !b->key || !b->timer || b->timer==b->key || !b->interpret || !b->owner ||
        !b->quiescent || !b->source || !b->word || !a || a->magic!=FL_MAGIC ||
        a->abi!=FL_ABI || a->bytes!=sizeof(*a) || !a->invoke) return SM_INVALID;
    if (s->running || s->ui.active || s->ui.keys.busy) return SM_BUSY;
    if (s->stopped) return s->stopped;
    const struct iq42_source *v=b->source;
    if (!v->attachment || !v->generation || v->attachment!=s->ui.attachment ||
        v->generation!=s->ui.keys.generation) return SM_GENERATION;
    if (v->owner!=b->owner) return SM_OWNER;
    if (!s->api) {
        s->binding=*b;
        s->api=a;
    } else if (!same_binding(s,b) || a!=s->api) return SM_OWNER;
    return SM_OK;
}

int iq42_publish(struct iq42_source *v,uint64_t generation,uint64_t level) {
    if (!v || !generation || generation!=v->generation || !v->owner || !v->attachment ||
        (level & (level-1))) return IQ4KO_BAD;
    if (v->level==level) return IQ4KO_OLD;
    if (v->level && level) return IQ4KO_PENDING;
    if (v->stamp==UINT64_MAX || (level && v->stamp==UINT64_MAX-1)) return IQ4KO_BAD;
    v->level=level;
    ++v->stamp;
    return IQ4KO_SENT;
}

/* Re-read the underlying level at the point of consumption. A fresh
 * authoritative zero is required, including releases during a write. */
static const struct iq4ko_event *sample(void *p) {
    struct live *l=p;
    struct iq42_session *s=l->s;
    const struct iq42_source *v=l->b->source;
    if (s->stopped || !same_binding(s,l->b) || v->owner!=l->b->owner || v->generation!=s->ui.keys.generation ||
        v->attachment!=s->ui.attachment || !v->stamp ||
        *l->b->word!=v->level) return 0;
    uint64_t serial=s->ui.keys.serial;
    if (v->level) {
        if (v->level & (v->level-1)) return 0;
        if (!s->ui.keys.held) ++serial;
        else if (v->stamp!=s->down_stamp || v->level!=s->ui.keys.held) return 0;
    } else if (!s->ui.keys.held || v->stamp!=s->down_stamp+1) return 0;
    l->current=(struct iq4ko_event){v->generation,serial,v->level,l->b->key,
                                    v->level?IQ4KO_DOWN:IQ4KO_UP};
    return &l->current;
}

/* SM_PRESS can synchronously call back into the source. Revalidate the
 * pinned word immediately before each actual interpreter invocation. If
 * the down was never delivered, dispatching a later UP would be incorrect. */
static void interpret(void *p,void *event) {
    struct live *l=p;
    struct iq42_session *s=l->s;
    const struct iq42_binding *b=l->b;
    const struct iq42_source *v=b->source;
    uint64_t expected=s->ui.keys.held;
    if (s->stopped || !same_binding(s,b) || v->owner!=b->owner ||
        v->generation!=s->ui.keys.generation || v->attachment!=s->ui.attachment ||
        v->drawing || v->outer_depth || v->stamp!=s->down_stamp+(!expected) ||
        v->level!=expected || *b->word!=expected ||
        (event!=b->key && !(expected && event==b->timer))) {
        s->stopped=SM_OBSERVATION;
        return;
    }
    b->interpret(b->owner,event);
}

static int finish(struct iq42_session *s,const struct iq42_binding *b,const struct fl_api *a) {
    struct iq4ko_ui *u=&s->ui;
    const struct iq42_source *v=b->source;
    if (!u->dirty || u->keys.held) return SM_ALREADY;
    if (!same_binding(s,b) || v->owner!=b->owner || v->attachment!=u->attachment || v->generation!=u->keys.generation)
        return SM_OWNER;
    if (v->outer_depth || v->drawing || b->quiescent(b->owner)!=1) return SM_BUSY;
    if (!same_binding(s,b) || v->owner!=b->owner || v->attachment!=u->attachment || v->generation!=u->keys.generation)
        return SM_OWNER;
    if (v->outer_depth || v->drawing) return SM_BUSY;
    return iq41_finish(u,a,u->attachment,u->keys.generation,u->keys.serial,1);
}

static int consume(struct iq42_session *s,const struct iq42_binding *b,const struct fl_api *a,
                   unsigned clock,uint64_t stamp) {
    struct iq4ko_ui *u=&s->ui;
    const struct iq42_source *v=b->source;
    struct live l={.s=s,.b=b};
    const struct iq4ko_driver d={interpret,sample,&l,&l};
    if (clock>IQ42_REPEAT || (!stamp)!=(clock==IQ42_IDLE)) return IQ4KO_BAD;
    if (v->drawing || v->outer_depth) return IQ4KO_BUSY;
    /* Drain an earlier busy finish before considering another key. */
    if (u->dirty && !u->keys.held) {
        int rc=finish(s,b,a);
        u->refresh_result=rc;
        if (rc<0 && rc!=SM_BUSY) s->stopped=rc;
        return clock==IQ42_IDLE?IQ4KO_OLD:IQ4KO_BUSY;
    }
    if (!clock && !u->keys.held) return IQ4KO_OLD;
    const struct iq4ko_event *e=0;
    struct iq4ko_event msg;
    uint64_t old=s->down_stamp;
    if (clock==IQ42_REPEAT) {
        if (!u->keys.held || stamp!=old) return IQ4KO_OLD;
        msg=(struct iq4ko_event){v->generation,u->keys.serial,0,b->timer,IQ4KO_TIMER};
        e=&msg;
    } else if (clock==IQ42_CHANGE) {
        if (stamp<=old || (!u->keys.held && old && stamp==old+1)) return IQ4KO_OLD;
        if (u->keys.held && stamp!=old+1) return IQ4KO_PENDING;
        if (stamp!=v->stamp) return IQ4KO_UNCONFIRMED;
        if (!u->keys.held && (stamp==UINT64_MAX || u->keys.serial==UINT64_MAX ||
            (old && stamp!=old+2) || (!old && stamp!=1))) return IQ4KO_UNCONFIRMED;
        const struct iq4ko_event *seen=sample(&l);
        if (!seen || !!u->keys.held==!!v->level) return IQ4KO_UNCONFIRMED;
        msg=*seen;
        e=&msg;
        if (v->level) s->down_stamp=stamp;
    }
    int rc=iq41_offer(u,&d,e,a,0);
    if (s->stopped) return IQ4KO_BAD;
    if (rc<=0) s->down_stamp=old;
    if (rc==IQ4KO_BAD && u->refresh_result<0 && u->refresh_result!=SM_BUSY)
        s->stopped=u->refresh_result;
    if (u->dirty && !u->keys.held && rc>=0) {
        int status=finish(s,b,a);
        u->refresh_result=status;
        if (status<0 && status!=SM_BUSY) s->stopped=status;
    }
    return rc;
}

int iq42_turn(struct iq42_session *s,const struct iq42_binding *b,const struct fl_api *a,
              unsigned clock,uint64_t stamp) {
    int ok=valid(s,b,a);
    if (ok) return ok==SM_BUSY?IQ4KO_BUSY:IQ4KO_BAD;
    s->running=1;
    int r=consume(s,b,a,clock,stamp);
    s->running=0;
    return r;
}

/* An NCM observation has its own retry latch. No key or release delivery
 * consults the successful-ACK bit. No polling or filesystem reads here. */
int iq42_ack(struct iq42_session *s,const struct iq42_binding *b,const struct fl_api *a,
             unsigned observed) {
    int ok=valid(s,b,a);
    if (ok) return ok;
    if (s->ack) return observed==s->observation ? SM_ALREADY : SM_OBSERVATION;
    if (observed!=SM_NCM_VERIFIED_NETWORK_ACTIVE && observed!=SM_NCM_VERIFIED_STOCK)
        return SM_OBSERVATION;
    if (s->ui.dirty || s->ui.keys.held || b->source->drawing || b->source->outer_depth)
        return SM_BUSY;
    s->running=1;
    struct sm_ncm_ack_v2 req={SM_ABI,sizeof req,s->ui.attachment,1,observed,0};
    int rc=(int)(intptr_t)a->invoke(SM_ACK_NCM,(uintptr_t)&req,sizeof req,0,0,0,0,0);
    s->ack_result=rc;
    if (rc!=SM_BUSY) {
        s->ack=1;
        s->observation=observed;
        if (rc!=SM_OK && rc!=SM_ALREADY) s->stopped=rc;
    }
    s->running=0;
    return rc;
}
