#include "route48.h"

struct offered48 { const struct t48_event *event; void *native; };

static void dispatch48(void *p,void *message) {
    struct route48 *s=p;
    const struct offered48 *m=message;
    unsigned row=(unsigned)t48_step(&s->touch,m->event);
    if (m->event->kind==T48_KEY) s->driver.key(s->driver.context,m->native);
    else if (row) s->driver.activate(s->driver.context,row);
}

static int settled48(const void *p) {
    const struct route48 *s=p;
    return t48_settled(&s->touch) && s->driver.settled(s->driver.context)==1;
}

static int ready48(const struct route48 *s) {
    if (!s) return SM_INVALID;
    if (s->running || s->closing) return SM_BUSY;
    if (!s->ui || s->closed) return SM_NOT_ATTACHED;
    if (s->live.generation!=s->touch.generation) return SM_GENERATION;
    return SM_OK;
}

int route48_open(struct route48 *s,const struct fl_api *api,uint64_t owner,uint64_t gen,
                 const struct route48_driver *d,unsigned slop,unsigned limit) {
    if (!s || !owner || !gen || !limit || !d || !d->context || !d->key ||
        !d->activate || !d->settled) return SM_INVALID;
    if (s->running || s->ui || s->closed || s->touch.generation ||
        s->live.drawing || s->live.outer_depth) return SM_BUSY;
    s->running=1;
    int rc=iq48_acquire(api,gen,&s->ui);
    if (!rc) {
        s->live=(struct iq47_live){.owner=owner,.generation=gen};
        s->driver=*d;
        if (!t48_bind(&s->touch,gen,slop,limit)) rc=SM_INVALID;
        else if (d->settled(d->context)!=1) rc=SM_BUSY;
        else {
            const struct iq47_binding b={&s->live,api,s,dispatch48,settled48};
            rc=s->ui->bind(&b);
        }
    }
    if (rc) *s=(struct route48){0};
    else {s->state.refresh=SM_ALREADY;s->running=0;}
    return rc;
}

int route48_close(struct route48 *s) {
    if (!s) return SM_INVALID;
    if (s->running || s->live.outer_depth || s->live.drawing) return SM_BUSY;
    if (!s->ui || s->closed) return SM_NOT_ATTACHED;
    s->running=1;
    s->closing=1;
    s->live.generation=0;
    int rc=s->ui->retire(s->touch.generation);
    if (!rc) *s=(struct route48){.closed=1};
    else s->running=0;
    return rc;
}

static int end48(struct route48 *s,const struct t48_event *e,int result) {
    /* A busy retirement cannot reopen input. The host retains the exact
     * event, or it may finish retirement directly with route48_close. */
    s->closing=2;
    s->close_seq=e->seq;
    s->close_kind=e->kind;
    s->close_result=result;
    int rc=route48_close(s);
    if (rc) s->closing=2;
    return rc?rc:result;
}

int route48_input(struct route48 *s,const struct t48_event *e,void *native) {
    if (s && !s->running && s->closing==2 && e &&
        e->seq==s->close_seq && e->kind==s->close_kind &&
        e->generation==s->touch.generation) return end48(s,e,s->close_result);
    int rc=ready48(s);
    if (rc) return rc;
    if (!e || (e->kind==T48_KEY)!=(native!=0)) return SM_INVALID;
    if (e->generation!=s->live.generation) return SM_GENERATION;
    if (e->seq && e->seq<=s->touch.seq) return SM_ALREADY;
    if (!e->seq || e->seq!=s->touch.seq+1 || e->ms<s->touch.ms ||
        e->kind<T48_DOWN || e->kind>T48_IDLE) {
        return end48(s,e,SM_OBSERVATION);
    }
    if (e->kind==T48_BACK || e->kind==T48_LEAVE) return end48(s,e,SM_OK);
    /* Still deliver a release or cancellation belonging to the active
     * gesture. A completed one gets a presentation boundary of its own. */
    if (s->live.drawing || s->awaiting || (s->state.pending && t48_settled(&s->touch)))
        return SM_BUSY;
    struct offered48 item={e,native};
    s->running=1;
    struct iq48_result result={0};
    rc=s->ui->deliver(s->live.generation,&item,&result);
    if (!rc) {
        s->state=result;
        if (result.refresh==SM_OK && !result.pending) s->awaiting=e->seq;
    }
    s->running=0;
    return rc;
}

int route48_idle(struct route48 *s) {
    int rc=ready48(s);
    if (rc) return rc;
    if (!s->state.pending || s->awaiting) return SM_ALREADY;
    if (s->live.drawing || s->live.outer_depth) return SM_BUSY;
    s->running=1;
    struct iq48_result result={0};
    rc=s->ui->idle(s->live.generation,&result);
    if (rc==SM_OK || rc==SM_ALREADY) {
        s->state=result;
        if (rc==SM_OK && !result.pending) s->awaiting=s->touch.seq;
    } else if (rc!=SM_BUSY) {
        s->state=(struct iq48_result){.refresh=rc};
    }
    s->running=0;
    return rc;
}

int route48_presented(struct route48 *s,uint64_t gen,uint64_t seq) {
    int rc=ready48(s);
    if (rc) return rc;
    if (gen!=s->live.generation) return SM_GENERATION;
    if (!s->awaiting) return SM_ALREADY;
    if (seq!=s->awaiting) return SM_OBSERVATION;
    if (s->live.drawing || s->live.outer_depth) return SM_BUSY;
    s->awaiting=0;
    return SM_OK;
}
