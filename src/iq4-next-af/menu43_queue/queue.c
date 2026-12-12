#include "queue.h"
static int match(const struct q43_queue *q,uint64_t ticket) {
    if (!q || !ticket) return Q43_INVALID;
    if (q->ticket!=ticket) return Q43_STALE;
    return q->closed?Q43_DEAD:0;
}
static void retire(struct q43_queue *q) {
    q->pending=0;
    q->closed=1;
}
int q43_open(struct q43_queue *q,uint64_t ticket,uint64_t generation,uint64_t attachment) {
    if (!q || !ticket || !generation || !attachment) return Q43_INVALID;
    if (q->running || (q->ticket && !q->closed)) return Q43_RETRY;
    if (ticket<=q->ticket) return Q43_STALE;
    *q=(struct q43_queue){.ticket=ticket,.generation=generation,.attachment=attachment};
    return Q43_POSTED;
}
int q43_close(struct q43_queue *q,uint64_t ticket) {
    int rc=match(q,ticket);
    if (rc) return rc;
    retire(q);
    /* The caller must retain active objects until the outer return. */
    return q->running?Q43_RETRY:Q43_RETIRED;
}
int q43_post(struct q43_queue *q,uint64_t ticket,unsigned event) {
    int rc=match(q,ticket);
    if (rc) return rc;
    if (event!=Q43_PARENT && event!=Q43_LIST) return Q43_INVALID;
    if (q->pending & event) return Q43_COALESCED;
    q->pending|=event;
    return Q43_POSTED;
}
static int ready(const struct q43_queue *q,const struct iq42_session *s) {
    if (!s || s->stopped || s->ui.attachment!=q->attachment ||
        s->ui.keys.generation!=q->generation) return -1;
    if (s->running || s->ui.active || s->ui.keys.busy || s->ui.keys.held || s->ui.dirty)
        return 0;
    const struct iq42_binding *b=&s->binding;
    const struct iq42_source *v=b->source;
    if (!s->api || !b->owner || !v || v->owner!=b->owner ||
        v->generation!=q->generation || v->attachment!=q->attachment) return -1;
    /* A second edge may already be waiting for interpretation. */
    if (v->outer_depth || v->drawing || v->level || !b->word || *b->word) return 0;
    if (s->down_stamp==UINT64_MAX || v->stamp!=(s->down_stamp?s->down_stamp+1:0)) return -1;
    return 1;
}
int q43_step(struct q43_queue *q,uint64_t ticket,const struct q43_target *target,unsigned tick) {
    int rc=match(q,ticket);
    if (rc) return rc;
    if (tick>1) return Q43_INVALID;
    if (q->running) return Q43_RETRY;
    unsigned pending=q->pending;
    if (!pending || (!tick && pending==Q43_FRAME)) return Q43_IDLE;
    if (!target || !target->context || !target->live || !target->deliver) return Q43_INVALID;
    if (target->ticket!=ticket) return Q43_STALE;
    struct q43_target t=*target;
    q->running=1;
    int live=t.live(t.context);
    if (live==1 && !q->closed) live=ready(q,t.input);
    /* quiescent is an external call. It may synchronously retire the
     * view, change focus or start a draw. Borrow only through return. */
    if (!q->closed && live==1) {
        const struct iq42_binding *b=&t.input->binding;
        if (!b->quiescent) live=-1;
        else if (b->quiescent(b->owner)!=1) live=0;
        if (!q->closed && live==1) live=t.live(t.context);
        if (!q->closed && live==1) live=ready(q,t.input);
    }
    if (q->closed || live<0) {
        retire(q);
        rc=Q43_RETIRED;
    } else if (live!=1) {
        rc=Q43_RETRY;
    } else {
        /* A nested post can change the priority during the live check.
         * Clear a single bit before dispatch. Posts during delivery survive. */
        unsigned event=q->pending & (0u-q->pending);
        q->pending&=~event;
        q->last=event;
        int result=t.deliver(t.context,event);
        if (q->closed) rc=Q43_RETIRED;
        else if (!result) {
            q->pending|=event;
            rc=Q43_RETRY;
        } else if (result!=1) {
            retire(q);
            rc=Q43_FAULT;
        } else {
            if (event==Q43_LIST) q->pending|=Q43_FRAME;
            rc=Q43_SENT;
        }
    }
    q->running=0;
    return rc;
}
int q43_admit(const struct q43_queue *q,uint64_t ticket,unsigned back) {
    int rc=match(q,ticket);
    if (rc) return rc;
    if (back>1) return Q43_INVALID;
    if (q->running || (!back && q->pending)) return Q43_RETRY;
    return Q43_POSTED;
}
