#ifndef IQ4_KEY_TURN_H
#define IQ4_KEY_TURN_H
#include <stdint.h>

/* One serialized owner, one non-reused generation, increasing press IDs.
 * Caller pins samples and owner through the synchronous dispatch. No threads,
 * pointers to borrowed events, or writes to native key state are retained. */
enum iq4ko_kind { IQ4KO_DOWN=1, IQ4KO_UP, IQ4KO_TIMER };
enum iq4ko_result { IQ4KO_BAD=-1, IQ4KO_BUSY=-2, IQ4KO_PENDING=-3,
                    IQ4KO_OLD=0, IQ4KO_SENT=1, IQ4KO_DRAINED=2 };
struct iq4ko_turn {
    uint64_t generation, serial, held;
    unsigned busy;
};
struct iq4ko_event {
    uint64_t generation, serial, mask;
    void *event;
    unsigned kind;
};
struct iq4ko_driver {
    void (*dispatch)(void *owner, void *event);
    /* Optional. Borrow a stable, observed event for this turn. A changed
     * dialog, missing sample or unpinned source MUST return NULL. */
    const struct iq4ko_event *(*sample)(void *source);
    void *owner, *source;
};
int iq4ko_step(struct iq4ko_turn *, const struct iq4ko_driver *, const struct iq4ko_event *);
#endif
