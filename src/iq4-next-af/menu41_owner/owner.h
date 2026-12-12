#ifndef IQ41_OWNER_H
#define IQ41_OWNER_H
#include "../menu_release_order/ui_owner.h"
#include "../menu40_idle/turn40.h"
/* Single UI owner. Use one zero-initialized ui per attachment. Finish only
 * after offer returns. Never pass the same key to a second dispatcher. */
int iq41_offer(struct iq4ko_ui *,const struct iq4ko_driver *,
               const struct iq4ko_event *,const struct fl_api *,unsigned);
int iq41_finish(struct iq4ko_ui *,const struct fl_api *,uint64_t attachment,
                uint64_t generation,uint64_t serial,unsigned safe);
#endif
