#include "key_turn.h"

int iq4ko_step(struct iq4ko_turn *t, const struct iq4ko_driver *d,
               const struct iq4ko_event *e) {
    if (!t || !d || !e || !d->dispatch || !d->owner || !e->event ||
        !t->generation || !e->serial) return IQ4KO_BAD;
    if (t->busy) return IQ4KO_BUSY;
    if (e->generation != t->generation) return IQ4KO_OLD;
    if (e->kind == IQ4KO_DOWN) {
        if (!e->mask || (e->mask & (e->mask - 1))) return IQ4KO_BAD;
        if (e->serial <= t->serial) return IQ4KO_OLD;
        /* Do not let a new press implicitly release an unresolved one.
         * Return ownership of the new event to the caller for retry. */
        if (t->held) return IQ4KO_PENDING;
        t->held = e->mask;
        t->serial = e->serial;
    } else {
        if (e->kind != IQ4KO_TIMER && e->kind != IQ4KO_UP) return IQ4KO_BAD;
        if (e->mask) return IQ4KO_BAD;
        if (e->serial != t->serial || !t->held) return IQ4KO_OLD;
        if (e->kind == IQ4KO_UP) t->held = 0;
    }
    t->busy = 1;
    int rc = IQ4KO_SENT;
    /* On a repeat, first look for a release that arrived between turns.
     * Do not deliver a repeat on top of that release. */
    const int timer = e->kind == IQ4KO_TIMER;
    if (!timer) d->dispatch(d->owner, e->event);
    if (t->held && d->sample) {
        const struct iq4ko_event *z = d->sample(d->source);
        if (z && z->generation == t->generation && z->serial == t->serial &&
            z->kind == IQ4KO_UP && !z->mask && z->event) {
            t->held = 0;
            d->dispatch(d->owner, z->event);
            rc = IQ4KO_DRAINED;
        }
    }
    if (timer && t->held) d->dispatch(d->owner, e->event);
    t->busy = 0;
    return rc;
}
