#include "ingress.h"
int q43_ingress(const struct q43_queue *q,uint64_t ticket,
                const struct iq42_session *s,struct iq42_source *src,
                uint64_t prior_stamp,uint64_t level) {
    if (!q || !ticket || !s || !src || (level&(level-1))) return Q43_INVALID;
    if (q->ticket!=ticket) return Q43_STALE;
    if (q->closed || s->stopped) return Q43_DEAD;
    const struct iq42_binding *b=&s->binding;
    if (!s->api || !b->owner || !b->word || !b->key || !b->timer ||
        b->key==b->timer || !b->interpret || !b->quiescent) return Q43_INVALID;
    if (b->source!=src || b->owner!=src->owner || !q->generation || !q->attachment ||
        src->generation!=q->generation || src->attachment!=q->attachment ||
        s->ui.keys.generation!=q->generation || s->ui.attachment!=q->attachment ||
        prior_stamp!=src->stamp) return Q43_STALE;
    if (*b->word!=src->level || (src->level&(src->level-1))) return Q43_INVALID;
    if (src->level==level) return Q43_IDLE;
    if (level) {
        /* No callback, allocation, dispatch or other writer before publish. */
        if (s->running || s->ui.active || s->ui.keys.busy || s->ui.dirty ||
            s->ui.keys.held || src->level || src->drawing || src->outer_depth)
            return Q43_RETRY;
        if (s->down_stamp==UINT64_MAX || s->ui.keys.serial==UINT64_MAX ||
            prior_stamp!=(s->down_stamp?s->down_stamp+1:0)) return Q43_STALE;
        int rc=q43_admit(q,ticket,level==1);
        if (rc!=Q43_POSTED) return rc;
    } else {
        /* Retain an unconsumed DOWN. Once held, a release may arrive
         * synchronously inside its interpretation, even with redraw pending. */
        if (!s->ui.keys.held) return Q43_RETRY;
        if (s->ui.keys.held!=src->level || s->down_stamp!=prior_stamp)
            return Q43_STALE;
    }
    return iq42_publish(src,q->generation,level)==IQ4KO_SENT ? Q43_POSTED : Q43_INVALID;
}
