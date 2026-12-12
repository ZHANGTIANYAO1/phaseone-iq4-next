#include "owner.h"
/* The old client already retains its pending state on BUSY. Defer only
 * the release operation so the actual call belongs to an outer return. */
static int defer_release(const struct fl_api *api,uint64_t attachment,uint64_t serial,uint32_t phase) {
    if (phase==IQ4_RELEASE40) return SM_BUSY;
    return iq4_turn40_send(api,attachment,serial,phase);
}
#define iq4_turn40_send defer_release
#define iq4ko_ui_run iq41_offer
#include "../menu40_idle/client.c"
#undef iq4ko_ui_run
#undef iq4_turn40_send

int iq41_finish(struct iq4ko_ui *ui,const struct fl_api *api,uint64_t attachment,
                uint64_t generation,uint64_t serial,unsigned safe) {
    if (!ui || !attachment || !generation || !serial) return SM_INVALID;
    if (attachment!=ui->attachment || generation!=ui->keys.generation) return SM_GENERATION;
    if (serial!=ui->keys.serial) return SM_OBSERVATION;
    if (safe!=1 || ui->active || ui->keys.busy || ui->keys.held) return SM_BUSY;
    if (!ui->dirty) return SM_ALREADY;
    ui->active=1;
    int rc=iq4_turn40_send(api,attachment,serial,IQ4_RELEASE40);
    ui->refresh_result=rc;
    /* Never discard on unverified ownership, wrong module or busy callback.
     * Caller retires the whole binding on teardown or terminal failure. */
    if (rc==SM_OK || rc==SM_ALREADY) ui->dirty=0;
    ui->active=0;
    return rc;
}
