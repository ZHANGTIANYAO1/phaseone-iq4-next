/* SPDX-License-Identifier: GPL-2.0-only */
#include "batch.h"

int rc76_begin(struct rc76_cache *c,uint64_t session,uint32_t clock)
{
    if (!c || !session || !clock) return RC64_INVALID;
    if (session<=c->session) return RC64_DOMAIN;
    c->session=session;
    c->ap_clock_id=clock;
    c->used=0;
    c->evicted=c->stale=c->oversized=0;
    return RC64_OK;
}

static int domain(const struct rc76_cache *c,struct rc76_key k)
{
    return c && k.ap_us && k.session && k.session==c->session &&
           k.source==RC64_BACK && k.ap_clock_id==c->ap_clock_id;
}

const struct rc76_batch *rc76_find(const struct rc76_cache *c,struct rc76_key k)
{
    if (!domain(c,k)) return 0;
    for (uint32_t i=0;i<c->used;i++)
        if (c->group[i].ap_us==k.ap_us) return &c->group[i];
    return 0;
}

/* Use AP time order, not delivery order, for eviction. This permits late
 * attempts and historical batch records to arrive in either order. */
static struct rc76_batch *slot(struct rc76_cache *c,uint64_t at)
{
    uint32_t n=0;
    for (uint32_t i=0;i<c->used;i++) {
        if (c->group[i].ap_us==at) return &c->group[i];
        if (c->group[i].ap_us<c->group[n].ap_us) n=i;
    }
    if (c->used<RC76_BATCHES) n=c->used++;
    else if (at<c->group[n].ap_us) { c->stale++; return 0; }
    else c->evicted++;
    struct rc76_batch *b=&c->group[n];
    b->ap_us=at;
    b->flags=b->count=b->gyro=0;
    return b;
}

static int rail(int16_t v) { return v==INT16_MAX || v==INT16_MIN; }

int rc76_offer(struct rc76_cache *c,struct rc76_key k,uint32_t flags,
               const struct rc76_row *rows,uint32_t n)
{
    const uint32_t result=RC76_READ_OK|RC76_READ_FAILED;
    if (!domain(c,k)) return RC64_DOMAIN;
    if ((flags & ~(RC76_ATTEMPT|result|RC76_SENSOR_LOSS|RC76_CLIPPED)) ||
        (flags&result)==result || (!n && !flags) || (n && !rows))
        return RC64_INVALID;
    if (n>RC76_ROWS) { c->oversized++; return RC64_RANGE; }
    uint32_t gyro=0;
    for (uint32_t i=0;i<n;i++) {
        const struct rc76_row *r=rows+i;
        if (r->kind==RC76_GYRO) gyro++;
        else if (r->kind!=RC76_ACCEL) return RC64_INVALID;
        if (i && r->receiver_id!=rows[i-1].receiver_id+1u) flags|=RC76_RX_GAP;
        if (rail(r->x) || rail(r->y) || rail(r->z)) flags|=RC76_RAIL;
    }
    struct rc76_batch *b=slot(c,k.ap_us);
    if (!b) return RC64_COVERAGE;
    b->flags|=flags;
    if ((b->flags&result)==result) b->flags|=RC76_CONFLICT;
    if (n && b->count) {
        if (n!=b->count) b->flags|=RC76_CONFLICT;
        else for (uint32_t i=0;i<n;i++) {
            const struct rc76_row *a=b->rows+i, *d=rows+i;
            if (a->receiver_id!=d->receiver_id || a->kind!=d->kind ||
                a->x!=d->x || a->y!=d->y || a->z!=d->z) {
                b->flags|=RC76_CONFLICT;
                break;
            }
        }
    } else if (n) {
        for (uint32_t i=0;i<n;i++) b->rows[i]=rows[i];
        b->count=(uint16_t)n;
        b->gyro=(uint16_t)gyro;
    }
    return b->flags&RC76_CONFLICT ? RC64_UNCERTAIN : RC64_OK;
}

int rc76_gyro(const struct rc76_cache *c,struct rc76_key k,uint32_t i,
              struct rc66_tick *out)
{
    if (!out) return RC64_INVALID;
    *out=(struct rc66_tick){.kind=RC64_AP_BATCH,.sample_err_ns=UINT32_MAX};
    const struct rc76_batch *b=rc76_find(c,k);
    if (!b || i>=b->count) return RC64_COVERAGE;
    if (b->flags&RC76_CONFLICT) return RC64_UNCERTAIN;
    const struct rc76_row *r=b->rows+i;
    if (r->kind!=RC76_GYRO) return RC64_INVALID;
    out->session=k.session;
    out->source=k.source;
    /* Zero status is unknown, not RC66_INTACT. Raw rails and receiver gaps
     * are distinct from an explicit saturation/overflow report. */
    if (b->flags&RC76_SENSOR_LOSS) out->status|=RC66_LOST;
    if (b->flags&RC76_CLIPPED) out->status|=RC66_SATURATED;
    out->counts[0]=r->x;
    out->counts[1]=r->y;
    out->counts[2]=r->z;
    return RC64_OK;
}
