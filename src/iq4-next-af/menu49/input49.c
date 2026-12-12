#include "input49.h"

static int identity(struct i49_queue *s) {
    if (!s) return SM_INVALID;
    if (s->inside) return SM_BUSY;
    if (!s->generation || s->closed) return SM_NOT_ATTACHED;
    s->inside=1;
    uint64_t owner=s->driver.owner(s->driver.row.context);
    s->inside=0;
    if (owner!=s->owner) return SM_OWNER;
    return SM_OK;
}
static int live(struct i49_queue *s) {
    int rc=identity(s);
    if (rc) return rc;
    if (s->closing) return SM_BUSY;
    if (s->fault) return s->fault;
    return s->generation==s->route.live.generation?SM_OK:SM_GENERATION;
}
static int stop(struct i49_queue *s,int rc) {
    if (!s->fault) s->fault=rc;
    return s->fault;
}
static int same(const struct i49_event *a,const struct i49_event *b){
    const struct t48_event *x=&a->value,*y=&b->value;
    return x->generation==y->generation && x->seq==y->seq && x->ms==y->ms &&
        x->kind==y->kind && x->bit==y->bit && x->contacts==y->contacts &&
        x->keys==y->keys && x->hit==y->hit && x->x==y->x && x->y==y->y &&
        a->timer==b->timer;
}

int i49_open(struct i49_queue *s,const struct fl_api *api,const struct i49_driver *d,
             uint64_t owner,uint64_t gen,unsigned slop,unsigned limit) {
    if (!s || !d || !d->present || !d->owner || !d->row.context || !owner || !gen)
        return SM_INVALID;
    if (s->generation || s->inside || s->closed) return SM_BUSY;
    s->inside=1;
    int rc=d->owner(d->row.context)==owner?
        route48_open(&s->route,api,owner,gen,&d->row,slop,limit):SM_OWNER;
    if (!rc) {
        s->owner=owner;
        s->driver=*d;
        s->generation=gen;
        /* Binding succeeded. Keep its storage pinned through retirement,
         * even if a callback changed the owner while acquiring the table. */
        if(d->owner(d->row.context)!=owner) rc=stop(s,SM_OWNER);
        else if(s->route.live.generation!=gen) rc=stop(s,SM_GENERATION);
    }
    s->inside=0;
    return rc;
}

int i49_post(struct i49_queue *s,const struct i49_event *ev) {
    int rc=live(s);
    if (rc) return rc;
    if (!ev) return SM_INVALID;
    const struct t48_event *e=&ev->value;
    if (e->generation!=s->generation) return SM_GENERATION;
    if (!e->seq) return stop(s,SM_OBSERVATION);
    if (e->seq<=s->accepted) {
        /* Detect changed retries within the retained ring, even after
         * consumption. Older duplicates can never reach the dispatcher. */
        if (s->accepted-e->seq<I49_CAPACITY &&
            !same(ev,&s->slots[(e->seq-1)%I49_CAPACITY])) return stop(s,SM_OBSERVATION);
        return SM_ALREADY;
    }
    if (e->seq!=s->accepted+1) return stop(s,SM_OBSERVATION);
    if (s->retry.value.seq && !same(&s->retry,ev)) return stop(s,SM_OBSERVATION);
    if (e->kind<T48_DOWN || e->kind>T48_IDLE || e->kind==T48_BACK || e->kind==T48_LEAVE)
        return SM_INVALID;
    const struct t48_event *last=s->accepted?&s->slots[(s->accepted-1)%I49_CAPACITY].value:0;
    unsigned keys=last?last->keys:0;
    if ((last && e->ms<last->ms) || ev->timer>1 ||
        (ev->timer && (e->kind!=T48_KEY || !keys || e->keys!=keys)) ||
        (e->kind!=T48_KEY && keys!=e->keys) ||
        (e->kind==T48_KEY && !ev->timer && keys==e->keys))
        return stop(s,SM_OBSERVATION);
    if (s->count==I49_CAPACITY) {
        s->retry=*ev;
        return SM_BUSY;
    }
    s->slots[(e->seq-1)%I49_CAPACITY]=*ev;
    s->retry.value.seq=0;
    s->accepted=e->seq;
    if (++s->count>s->peak) s->peak=s->count;
    return SM_OK;
}

static int normalize(struct i49_queue *s,int rc) {
    if (s->driver.owner(s->driver.row.context)!=s->owner) return stop(s,SM_OWNER);
    if (s->route.live.generation!=s->generation) return stop(s,SM_GENERATION);
    if (s->route.state.refresh<0 && s->route.state.refresh!=SM_BUSY)
        return stop(s,s->route.state.refresh);
    return rc==SM_OK || rc==SM_ALREADY || rc==SM_BUSY?rc:stop(s,rc<0?rc:SM_INVALID);
}
int i49_step(struct i49_queue *s,uint64_t generation) {
    if (s && (!generation || generation!=s->generation)) return SM_GENERATION;
    int rc=live(s);
    if (rc) return rc;
    struct route48 *r=&s->route;
    if (r->awaiting || r->live.outer_depth || r->live.drawing) return SM_BUSY;
    if (r->state.pending && t48_settled(&r->touch)) {
        s->inside=1;
        rc=normalize(s,route48_idle(r));
        s->inside=0;
        return rc;
    }
    if (!s->count) return SM_ALREADY;
    struct i49_event *ev=&s->slots[s->head];
    if (ev->value.seq!=s->consumed+1) return stop(s,SM_OBSERVATION);
    s->inside=1;
    rc=route48_input(r,&ev->value,ev->value.kind==T48_KEY?ev:0);
    if (rc==SM_OK) {
        ++s->consumed;
        --s->count;
        s->head=(s->head+1)%I49_CAPACITY;
    } else if (rc==SM_ALREADY) rc=SM_OBSERVATION;
    rc=normalize(s,rc);
    s->inside=0;
    return rc;
}
int i49_frame(struct i49_queue *s,uint64_t generation) {
    if (s && (!generation || generation!=s->generation)) return SM_GENERATION;
    int rc=live(s);
    if (rc) return rc;
    struct route48 *r=&s->route;
    if (r->live.outer_depth || r->live.drawing) return SM_BUSY;
    uint64_t seq=r->awaiting;
    if (!seq) return SM_ALREADY;
    if (seq!=s->consumed || seq<=s->painted) return stop(s,SM_OBSERVATION);
    struct i49_receipt result={0};
    s->inside=1;
    r->live.drawing=1;
    rc=s->driver.present(s->driver.row.context,s->generation,seq,&result);
    r->live.drawing=0;
    if (rc==SM_OK) {
        if (result.generation!=s->generation || result.seq!=seq) rc=SM_OBSERVATION;
        else if (s->driver.owner(s->driver.row.context)!=s->owner) rc=SM_OWNER;
        else {
            rc=route48_presented(r,result.generation,result.seq);
            if (rc==SM_OK) s->painted=seq;
            else rc=SM_OBSERVATION;
        }
    } else if (rc!=SM_BUSY && rc>=0) rc=SM_INVALID;
    rc=normalize(s,rc);
    s->inside=0;
    return rc;
}
int i49_clear(struct i49_queue *s,uint64_t generation) {
    if (s && (!generation || generation!=s->generation)) return SM_GENERATION;
    int rc=live(s);
    if (rc) return rc;
    const struct route48 *r=&s->route;
    if (s->count || s->retry.value.seq || r->state.pending || r->awaiting || r->live.outer_depth ||
        r->live.drawing || !t48_settled(&r->touch)) return SM_BUSY;
    return SM_OK;
}
int i49_close(struct i49_queue *s,uint64_t generation,int stopped,int isolated) {
    if (s && (!generation || generation!=s->generation)) return SM_GENERATION;
    int rc=identity(s);
    if (rc) return rc;
    if (stopped!=1 || (isolated!=0 && isolated!=1)) return SM_INVALID;
    if (!s->closing && !isolated && (rc=i49_clear(s,generation))) return rc;
    if (s->route.live.outer_depth || s->route.live.drawing) return SM_BUSY;
    s->inside=1;
    if (!isolated && s->driver.row.settled(s->driver.row.context)!=1) rc=SM_BUSY;
    else {
        s->closing=1;
        rc=route48_close(&s->route);
        if (!rc) {
            s->closed=1;
            s->count=0;
            s->driver=(struct i49_driver){0};
        }
    }
    s->inside=0;
    return rc;
}
