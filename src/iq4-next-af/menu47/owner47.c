#include "owner47.h"
#include <limits.h>

static int identity(const struct iq47_owner *h) {
    if (!h || !h->b.live) return SM_INVALID;
    if (!h->generation || h->generation != h->b.live->generation) return SM_GENERATION;
    if (!h->owner || h->owner != h->b.live->owner) return SM_OWNER;
    return SM_OK;
}

int iq47_bind(struct iq47_owner *h, const struct iq47_binding *b) {
    if (h && h->b.live) return SM_BUSY;
    if (!h || !b || !b->live || !b->live->generation || !b->live->owner ||
        !b->context || !b->dispatch || !b->settled || !b->api ||
        b->api->magic != FL_MAGIC || b->api->abi != FL_ABI ||
        b->api->bytes != sizeof(*b->api) || !b->api->invoke) return SM_INVALID;
    if (b->live->drawing || b->live->outer_depth) return SM_BUSY;
    *h = (struct iq47_owner){.b = *b, .owner = b->live->owner,
        .generation = b->live->generation, .refresh = SM_ALREADY};
    return SM_OK;
}

int iq47_idle(struct iq47_owner *h) {
    int rc = identity(h);
    if (rc) return rc;
    if (h->depth || h->inside) return SM_BUSY;
    if (!h->pending) return SM_ALREADY;
    if (h->b.live->outer_depth || h->b.live->drawing) return SM_BUSY;
    h->inside = 1;
    int settled = h->b.settled(h->b.context);
    rc = identity(h);
    if (!rc && (h->b.live->outer_depth || h->b.live->drawing || settled != 1))
        rc = SM_BUSY;
    if (!rc) {
        rc = iq4_owner_photo_idle(h->b.api, h->generation);
        int after = identity(h);
        if (after) rc = after;
        else if (rc > SM_ALREADY) rc = SM_INVALID;
    }
    if (rc != SM_BUSY) h->pending = 0;
    h->inside = 0;
    h->refresh = rc;
    return rc;
}

int iq47_deliver(struct iq47_owner *h, void *event) {
    int rc = identity(h);
    if (rc) return rc;
    if (!event) return SM_INVALID;
    if (h->inside || h->depth == UINT_MAX || h->b.live->drawing) return SM_BUSY;
    ++h->depth;
    h->b.dispatch(h->b.context, event);
    --h->depth;
    /* A network ACK has no bearing on subsequent menu changes. A prior
     * terminal observer failure disables only refresh for this attachment. */
    if (h->refresh < 0 && h->refresh != SM_BUSY) return SM_OK;
    rc = identity(h);
    if (rc) {
        h->pending = 0;
        h->refresh = rc;
        return SM_OK;
    }
    h->pending = 1;
    if (!h->depth) h->refresh = iq47_idle(h);
    return SM_OK;
}
