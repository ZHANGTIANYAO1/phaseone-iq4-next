#include "stream.h"

int q44_open(struct q44_queue *q,uint64_t ticket,uint64_t generation,uint64_t attachment) {
    if (!q) return Q43_INVALID;
    int rc=q43_open(&q->current,ticket,generation,attachment);
    if (rc==Q43_POSTED) q->later=q->stage=0;
    return rc;
}
int q44_start(struct q44_input *p,uint64_t ticket,uint64_t max_age) {
    if (!p || !ticket || !max_age) return Q43_INVALID;
    if (p->ticket>=ticket) return Q43_STALE;
    p->ticket=ticket;
    p->word=p->serial=p->level=p->clock=0;
    p->max_age=max_age;
    p->pressed_at=0;
    p->session_id=p->queue_id=0;
    p->head=p->count=p->broken=p->cancelled=0;
    return Q43_POSTED;
}

static int lost(struct q44_input *p) {
    p->broken=1;
    return Q44_RESYNC;
}
static void pop(struct q44_input *p) {
    p->head=(p->head+1)%Q44_CAP;
    --p->count;
}
int q44_capture(struct q44_input *p,uint64_t ticket,uint64_t serial,uint64_t level,uint64_t now) {
    if (!p || !ticket) return Q43_INVALID;
    if (p->ticket!=ticket) return Q43_STALE;
    if (p->broken) return Q44_RESYNC;
    if (!serial || (level&(level-1))) return lost(p);
    if (serial<p->serial) return Q43_STALE;
    if (serial==p->serial) return level==p->level ? Q43_IDLE : lost(p);
    if (serial!=p->serial+1 || (!p->level)==(!level) || now<p->clock ||
        (level && serial==UINT64_MAX)) return lost(p);
    /* Back supersedes queued, unissued full taps. Never cancel the
     * release of a press already handed to the consumer. */
    if (level==1) {
        unsigned keep=p->word!=0;
        if (p->count<keep) return lost(p);
        unsigned n=(p->count-keep)/2;
        p->cancelled=UINT32_MAX-p->cancelled<n?UINT32_MAX:p->cancelled+n;
        p->count=keep;
    }
    if (p->count>=Q44_CAP) return lost(p);
    p->ring[(p->head+p->count)%Q44_CAP]=(struct q44_edge){level,now};
    ++p->count;
    p->clock=now;
    p->serial=serial;
    p->level=level;
    return Q43_POSTED;
}

int q44_emit(struct q44_input *p,uint64_t ticket,struct q44_queue *q,
             const struct iq42_session *s,struct iq42_source *v,uint64_t now) {
    if (!p || !ticket || !q || !s || !v) return Q43_INVALID;
    if (p->ticket!=ticket || q->current.ticket!=ticket ||
        s->binding.word!=&p->word || s->binding.source!=v) return Q43_STALE;
    if (q->current.closed || s->stopped) return Q43_DEAD;
    if (p->session_id && (p->session_id!=(uintptr_t)s || p->queue_id!=(uintptr_t)q))
        return Q43_STALE;
    if (!s->api || !s->binding.owner || s->binding.owner!=v->owner ||
        s->ui.attachment!=q->current.attachment || v->attachment!=q->current.attachment ||
        s->ui.keys.generation!=q->current.generation || v->generation!=q->current.generation ||
        v->level!=p->word) return Q43_STALE;
    /* A gap is terminal. Only drain a previously recorded matching UP
     * for a press already delivered. Never synthesize a missing release. */
    if (now<p->clock) return lost(p);
    if (p->broken && (!p->word || !p->count || p->ring[p->head].level)) return Q44_RESYNC;
    p->clock=now;
    if (!p->count) return Q43_IDLE;
    struct q44_edge e=p->ring[p->head];
    if (e.level && now-e.at>p->max_age) {
        /* Never fire a stale press after a stall. Retain a lone DOWN
         * until its release is observed. No fictitious release or frame. */
        if (p->count>=2) {pop(p);pop(p);}
        return Q44_EXPIRED;
    }
    if (q->stage && e.level>1) return Q43_RETRY;
    int rc=q43_ingress(&q->current,ticket,s,v,v->stamp,e.level);
    if (rc==Q43_POSTED) {
        /* Give the waiting press one slot after a completed frame.
         * Carry repeated invalidations into its new refresh pass. */
        if (e.level>1 && q->later) {
            q->current.pending=q->later;
            q->later=0;
        }
        if (e.level) p->pressed_at=e.at;
        p->session_id=(uintptr_t)s;
        p->queue_id=(uintptr_t)q;
        p->word=e.level;
        pop(p);
    } else if (rc==Q43_IDLE) return lost(p);
    return rc;
}

/* One successful pass per priority before repeating it. Coalescing is
 * restricted to dirty notifications. A real frame tick is still required. */
int q44_post(struct q44_queue *q,uint64_t ticket,unsigned kind) {
    if (!q || !ticket || (kind!=Q43_PARENT && kind!=Q43_LIST)) return Q43_INVALID;
    struct q43_queue *c=&q->current;
    if (c->ticket!=ticket) return Q43_STALE;
    if (c->closed) return Q43_DEAD;
    if (c->running || kind<=q->stage || (c->pending&Q43_FRAME) || (!c->pending && !q->stage && q->later)) {
        int rc=(q->later&kind)?Q43_COALESCED:Q43_POSTED;
        q->later|=kind;
        return rc;
    }
    return q43_post(c,ticket,kind);
}
int q44_step(struct q44_queue *q,uint64_t ticket,const struct q43_target *t,unsigned tick) {
    if (!q || !ticket || tick>1) return Q43_INVALID;
    struct q43_queue *c=&q->current;
    if (c->ticket!=ticket) return Q43_STALE;
    if (c->closed) return Q43_DEAD;
    if (c->running) return Q43_RETRY;
    /* The owner forwards synchronous posts before its next pump.
     * No list subscription responded. Report the missing acknowledgement
     * without fabricating a list delivery or a successful frame. */
    if (t && t->ticket!=ticket) return Q43_STALE;
    if (!c->pending && q->stage==Q43_PARENT) {
        q->stage=0;
        return Q44_NO_LIST;
    }
    if (!c->pending && q->later) {
        if (!t || t->ticket!=ticket) return t?Q43_STALE:Q43_INVALID;
        c->pending=q->later;
        q->later=q->stage=0;
    }
    int rc=q43_step(c,ticket,t,tick);
    if (c->closed) q->later=q->stage=0;
    else if (rc==Q43_SENT) {
        q->stage=c->last==Q43_FRAME?0:c->last;
        if (c->last==Q43_PARENT && (q->later&Q43_LIST)) {
            c->pending|=Q43_LIST;
            q->later&=~Q43_LIST;
        }
    }
    return rc;
}

int q44_turn(struct q44_input *p,uint64_t ticket,const struct q44_queue *q,
             struct iq42_session *s,const struct iq42_binding *b,unsigned kind,
             uint64_t stamp,uint64_t now) {
    if (!p || !ticket || !q || !s || !b || !b->source || !s->api ||
        ticket!=p->ticket || ticket!=q->current.ticket || q->current.closed ||
        p->session_id!=(uintptr_t)s || p->queue_id!=(uintptr_t)q ||
        kind>IQ42_REPEAT || (!stamp)!=(kind==IQ42_IDLE) ||
        s->stopped || s->binding.word!=&p->word || b->word!=&p->word ||
        s->ui.keys.generation!=q->current.generation || s->ui.attachment!=q->current.attachment ||
        !b->owner || !b->key || !b->timer || !b->interpret || !b->quiescent ||
        b->key!=s->binding.key || b->timer!=s->binding.timer ||
        b->interpret!=s->binding.interpret || b->quiescent!=s->binding.quiescent ||
        s->binding.source!=b->source || b->owner!=s->binding.owner ||
        b->source->owner!=b->owner || b->source->level!=p->word ||
        b->source->generation!=q->current.generation ||
        b->source->attachment!=q->current.attachment) return IQ4KO_BAD;
    if (s->running || q->current.running || s->ui.active || s->ui.keys.busy)
        return IQ4KO_BUSY;
    if (now<p->clock) return lost(p);
    p->clock=now;
    if (p->broken && (p->word || (!s->ui.keys.held &&
        !(s->ui.dirty && kind==IQ42_IDLE)))) return Q44_RESYNC;
    /* A DOWN may be published but not yet accepted by the owner. Never
     * age an already held key out of existence: its release is required. */
    if (p->word && !s->ui.keys.held) {
        unsigned back=p->word!=1 && p->count>=2 && p->ring[(p->head+1)%Q44_CAP].level==1;
        if (back || now-p->pressed_at>p->max_age) {
            s->stopped=SM_OBSERVATION;
            p->broken=1;
            return back?Q44_RESYNC:Q44_EXPIRED;
        }
    }
    return iq42_turn(s,b,s->api,kind,stamp);
}
