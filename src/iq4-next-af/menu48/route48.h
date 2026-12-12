#ifndef IQ48_ROUTE_H
#define IQ48_ROUTE_H
#include "ui48.h"
#include "../menu48_touch/touch48.h"

/* One zero-initialized, pinned object per menu lifetime. Keep every call,
 * including presentation and teardown, on the verified UI owner thread.
 * The host serializes keys, timers and touches in one stream. */
struct route48_driver {
    void *context;
    void (*key)(void *,void *native_event);
    void (*activate)(void *,unsigned row);
    int (*settled)(const void *);
};
struct route48 {
    const struct iq48_ui *ui;
    struct iq47_live live;
    struct route48_driver driver;
    struct t48 touch;
    struct iq48_result state;
    uint64_t awaiting;
    unsigned running,closed,closing,close_kind;
    uint64_t close_seq;
    int close_result;
};
int route48_open(struct route48 *,const struct fl_api *,uint64_t owner,uint64_t generation,
                 const struct route48_driver *,unsigned slop,unsigned limit_ms);
/* UP, key and timer events carry authoritative post-event masks. A native
 * object is required only for T48_KEY, which also covers timer repeats.
 * SM_OK consumes once. Retain the original event upstream on SM_BUSY.
 * Discard duplicates (SM_ALREADY). A gap or clock reversal ends the stream. */
int route48_input(struct route48 *,const struct t48_event *,void *native_event);
int route48_idle(struct route48 *);
/* Acknowledge only after the corresponding list actually painted. */
int route48_presented(struct route48 *,uint64_t generation,uint64_t seq);
/* Stop the producer and drain any external widget references before closing. */
int route48_close(struct route48 *);
#endif
