#include "ui_owner.h"
#include "../menu_idle_refresh/idle.h"

/* Optional idle check. Caller must already have returned from the outermost
 * UI dispatch. This cannot establish thread quiescence on its own. Use only
 * with a module supporting the photo-only flag. */
int iq4ko_ui_idle(struct iq4ko_ui *ui, const struct fl_api *api) {
    if (!ui || !ui->keys.generation || !ui->attachment || !api ||
        api->magic!=FL_MAGIC || api->abi!=FL_ABI ||
        api->bytes!=sizeof(*api) || !api->invoke) return SM_INVALID;
    if (ui->active || ui->keys.busy || ui->keys.held) return SM_BUSY;
    ui->active=1;
#ifdef IQ4KO_FULL_CONTROL
    int rc=iq4_owner_after_dispatch(api,ui->attachment);
#else
    int rc=ui->dirty ? iq4_owner_after_dispatch(api,ui->attachment)
                     : iq4_owner_photo_idle(api,ui->attachment);
#endif
    if (rc!=SM_ALREADY || ui->dirty) ui->refresh_result=rc;
    if (rc!=SM_BUSY) ui->dirty=0;
    ui->active=0;
    return rc;
}
