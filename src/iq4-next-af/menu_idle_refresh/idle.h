#ifndef IQ4_MENU_IDLE_H
#define IQ4_MENU_IDLE_H
#include "../menu_owner_refresh/owner_refresh.h"
/* A distinct value, not a bit to combine with AFTER_DISPATCH. */
#define IQ4_OWNER_PHOTO_IDLE 2u
static inline int iq4_owner_photo_idle(const struct fl_api *api,uint64_t generation) {
    if (!api || api->magic!=FL_MAGIC || api->abi!=FL_ABI ||
        api->bytes!=sizeof(*api) || !api->invoke || !generation) return SM_INVALID;
    const struct iq4_owner_refresh_v2 r={SM_ABI,sizeof r,generation,IQ4_OWNER_PHOTO_IDLE,0};
    return (int)(intptr_t)api->invoke(IQ4_OWNER_REFRESH_V2,(uintptr_t)&r,sizeof r,0,0,0,0,0);
}
#endif
