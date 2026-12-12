#include "ui_owner.h"

int iq4ko_ui_run(struct iq4ko_ui *ui, const struct iq4ko_driver *d,
                 const struct iq4ko_event *e, const struct fl_api *api, unsigned photo) {
    if (!ui || !d || !d->sample || !d->dispatch || !d->owner ||
        !ui->attachment || !ui->keys.generation || photo>1 ||
        (photo && (!e || e->kind!=IQ4KO_DOWN))) return IQ4KO_BAD;
    if (ui->active || ui->keys.busy) return IQ4KO_BUSY;
    struct iq4ko_turn *t=&ui->keys;
    ui->active=1;
    int rc=IQ4KO_OLD;
    if (!e) {
        if (t->held) {
            const struct iq4ko_event *z=d->sample(d->source);
            if (!z || z->kind!=IQ4KO_UP || z->generation!=t->generation ||
                z->serial!=t->serial || z->mask || !z->event) rc=IQ4KO_PENDING;
            else rc=iq4ko_step(t,d,z);
        }
    } else if (e->generation==t->generation && e->serial &&
               (e->kind==IQ4KO_DOWN ? e->serial>t->serial :
                                     e->serial==t->serial && t->held)) {
        if (e->kind==IQ4KO_DOWN && t->held) {
            rc=IQ4KO_PENDING;
        } else if (e->kind==IQ4KO_TIMER) {
            const struct iq4ko_event *s=d->sample(d->source);
            if (e->mask || !e->event) rc=IQ4KO_BAD;
            else if (!s || !s->event || s->generation!=t->generation ||
                     s->serial!=t->serial) rc=IQ4KO_UNCONFIRMED;
            else if (s->kind==IQ4KO_UP && !s->mask) {
                rc=iq4ko_step(t,d,s);
                if (rc==IQ4KO_SENT) rc=IQ4KO_DRAINED;
            } else if (s->kind==IQ4KO_DOWN && s->mask==t->held) {
                struct iq4ko_driver repeat=*d;
                repeat.sample=0;
                rc=iq4ko_step(t,&repeat,e);
            } else rc=IQ4KO_UNCONFIRMED;
        } else {
            /* Metadata alone cannot prove the underlying value. The source
             * confirms a pinned value in the actual event, or returns NULL. */
            const struct iq4ko_event *s=d->sample(d->source);
            if (!s || s->event!=e->event || s->kind!=e->kind ||
                s->generation!=e->generation || s->serial!=e->serial ||
                s->mask!=e->mask) rc=IQ4KO_UNCONFIRMED;
            else rc=iq4ko_step(t,d,e);
        }
    }
    if (photo && rc>0) ui->dirty=1;
    /* Do not refresh while a press owns the menu. Reject callback re-entry
     * for the full notification, even after the interpreter has returned. */
    if (ui->dirty && !t->held && rc>=0 && (rc>0 || !e)) {
        ui->refresh_result=iq4_owner_after_dispatch(api,ui->attachment);
        ui->dirty=(ui->refresh_result==SM_BUSY);
    }
    ui->active=0;
    return rc;
}
