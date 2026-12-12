#ifndef IQ4_MENU_TURN40_H
#define IQ4_MENU_TURN40_H
#include "../menu_owner_refresh/module.h"
#define IQ4_TURN40 0x534d0206u
enum { IQ4_PRESS40=1, IQ4_RELEASE40=2 };
struct iq4_turn40 {
    uint32_t abi, bytes;
    uint64_t generation, serial;
    uint32_t phase, reserved;
};
_Static_assert(sizeof(struct iq4_turn40)==32,"turn ABI");
static inline int iq4_turn40_send(const struct fl_api *a,uint64_t gen,uint64_t seq,uint32_t phase) {
    if (!a || a->magic!=FL_MAGIC || a->abi!=FL_ABI || a->bytes!=sizeof(*a) || !a->invoke)
        return SM_INVALID;
    const struct iq4_turn40 r={SM_ABI,sizeof r,gen,seq,phase,0};
    return (int)(intptr_t)a->invoke(IQ4_TURN40,(uintptr_t)&r,sizeof r,0,0,0,0,0);
}
#endif
