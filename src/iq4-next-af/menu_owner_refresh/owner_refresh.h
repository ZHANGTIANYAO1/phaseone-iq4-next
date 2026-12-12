#ifndef IQ4_OWNER_REFRESH_V2_H
#define IQ4_OWNER_REFRESH_V2_H
#include "module.h"
/* Optional extension. Valid only on the attached UI owner in an idle turn
 * after input dispatch has unwound, outside paint and observer callbacks. */
#define IQ4_OWNER_REFRESH_V2 0x534d0205u
#define IQ4_OWNER_AFTER_DISPATCH 1u
struct iq4_owner_refresh_v2 {
    uint32_t abi,bytes;
    uint64_t generation;
    uint32_t flags,reserved;
};
static inline int iq4_owner_after_dispatch(const struct fl_api *api,uint64_t generation) {
    if (!api || api->magic!=FL_MAGIC || api->abi!=FL_ABI ||
        api->bytes!=sizeof(*api) || !api->invoke || !generation) return SM_INVALID;
    const struct iq4_owner_refresh_v2 r={
        SM_ABI,sizeof(r),generation,IQ4_OWNER_AFTER_DISPATCH,0
    };
    return (int)(intptr_t)api->invoke(IQ4_OWNER_REFRESH_V2,(uintptr_t)&r,sizeof(r),0,0,0,0,0);
}
#endif
