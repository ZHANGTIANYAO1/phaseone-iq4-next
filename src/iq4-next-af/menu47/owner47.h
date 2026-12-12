#ifndef IQ4_OWNER47_H
#define IQ4_OWNER47_H
#include "../menu_idle_refresh/idle.h"

/* Initialize the entire owner to zero. Bind once per object.
 * One serialized UI owner, after verified attachment. Pin this binding, live
 * state and callbacks until every call has returned. Never reuse a generation.
 * outer_depth counts enclosing scopes outside this driver. settled is a pure,
 * non-reentrant snapshot of all input state for this binding. */
struct iq47_live {
    uint64_t owner, generation;
    unsigned outer_depth, drawing;
};
struct iq47_binding {
    const struct iq47_live *live;
    const struct fl_api *api;
    void *context;
    void (*dispatch)(void *, void *);
    int (*settled)(const void *);
};
struct iq47_owner {
    struct iq47_binding b;
    uint64_t owner, generation;
    unsigned depth, pending, inside;
    int refresh;
};
int iq47_bind(struct iq47_owner *, const struct iq47_binding *);
/* SM_OK means exactly one native delivery, even if the subsequent refresh
 * fails. Never retry a delivered input. Other returns mean no delivery.
 * Dispatch nested through this owner only. Before teardown invalidate live
 * generation, unwind all callers and discard the entire owner. */
int iq47_deliver(struct iq47_owner *, void *event);
/* Retry a pending refresh at a known outer idle boundary. No input replay. */
int iq47_idle(struct iq47_owner *);
#endif
