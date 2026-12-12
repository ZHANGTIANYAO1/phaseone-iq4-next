#ifndef IQ4KO_UI_OWNER_H
#define IQ4KO_UI_OWNER_H
#include "key_turn.h"
#include "../menu_owner_refresh/owner_refresh.h"

struct iq4ko_ui {
    struct iq4ko_turn keys;
    uint64_t attachment;
    unsigned active, dirty;
    int refresh_result;
};
enum { IQ4KO_UNCONFIRMED=-4 };
/* Run on a single UI owner. A NULL offer is an idle turn, including a chance
 * to consume the underlying pinned zero BEFORE publishing the next key.
 * Return value describes input handling. Inspect refresh_result separately. */
int iq4ko_ui_run(struct iq4ko_ui *, const struct iq4ko_driver *,
                 const struct iq4ko_event *, const struct fl_api *, unsigned photo);
#endif
