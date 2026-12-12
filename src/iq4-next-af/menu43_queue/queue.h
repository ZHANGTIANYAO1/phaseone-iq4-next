#ifndef IQ4_MENU_QUEUE_43_H
#define IQ4_MENU_QUEUE_43_H
#include "../menu42_input/input.h"

/* One UI thread. Only idempotent invalidations, never input or preference
 * writes. A new ticket must be allocated before reusing any UI instance. */
enum q43_event { Q43_PARENT=1, Q43_LIST=2, Q43_FRAME=4 };
enum q43_result {
    Q43_INVALID=-5, Q43_DEAD=-4, Q43_STALE=-3, Q43_RETRY=-2, Q43_FAULT=-1,
    Q43_IDLE=0, Q43_POSTED=1, Q43_COALESCED=2, Q43_SENT=3, Q43_RETIRED=4
};
struct q43_queue {
    uint64_t ticket, generation, attachment;
    uint32_t pending, running, closed, last;
};
/* The host lends the current endpoints during one pump only. No event,
 * handler, frame buffer or callback address is stored in q43_queue. */
struct q43_target {
    uint64_t ticket;
    const struct iq42_session *input;
    void *context;
    int (*live)(void *); /* 1 current, 0 busy, -1 retired */
    int (*deliver)(void *,unsigned); /* 1 handled, 0 retry, -1 terminal */
};
int q43_open(struct q43_queue *,uint64_t ticket,uint64_t generation,uint64_t attachment);
int q43_close(struct q43_queue *,uint64_t ticket);
int q43_post(struct q43_queue *,uint64_t ticket,unsigned event);
/* Before publishing a new press. Preserve the incoming press upstream
 * on RETRY. The previous release and its timer must always be accepted. */
int q43_admit(const struct q43_queue *,uint64_t ticket,unsigned back);
int q43_step(struct q43_queue *,uint64_t ticket,const struct q43_target *,unsigned frame_tick);
#endif
