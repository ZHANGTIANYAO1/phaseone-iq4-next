#ifndef IQ4_INPUT42_H
#define IQ4_INPUT42_H
#include "../menu41_owner/owner.h"

/* One serialized owner. The owner pins the source, the event, and its
 * observed word for this call. Stamp increments once per confirmed change.
 * A new binding is mandatory on producer restart or any unresolved gap. */
enum iq42_clock { IQ42_IDLE=0, IQ42_CHANGE=1, IQ42_REPEAT=2 };
struct iq42_source {
    uint64_t generation, attachment, stamp, level;
    void *owner;
    uint32_t outer_depth, drawing;
};
struct iq42_binding {
    const struct iq42_source *source;
    const volatile uint64_t *word;
    void *owner, *key, *timer;
    void (*interpret)(void *,void *);
    int (*quiescent)(const void *);
};
struct iq42_session {
    struct iq4ko_ui ui;
    uint64_t down_stamp;
    unsigned running;
    int stopped;
    unsigned ack;
    int ack_result;
    unsigned observation;
    struct iq42_binding binding;
    const struct fl_api *api;
};
int iq42_turn(struct iq42_session *,const struct iq42_binding *,const struct fl_api *,
              unsigned clock,uint64_t stamp);
int iq42_ack(struct iq42_session *,const struct iq42_binding *,const struct fl_api *,
             unsigned observed);
int iq42_publish(struct iq42_source *,uint64_t generation,uint64_t level);
#endif
