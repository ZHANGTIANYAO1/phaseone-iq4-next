#ifndef IQ4_INPUT49_H
#define IQ4_INPUT49_H
#include "../menu48/route48.h"
enum { I49_CAPACITY=16 };
struct i49_event { struct t48_event value; unsigned timer; };
struct i49_receipt { uint64_t generation,seq; };
/* Single verified UI owner. Copy values into the queue before accepting
 * another input. The key callback borrows a const i49_event for the call,
 * not an OS event pointer. It dispatches an owner-managed native object.
 * settled() reports only the last delivered state, never a future sample.
 * present() returns SM_OK with a receipt only after the indicated list
 * has actually painted. Return SM_BUSY while waiting for that frame. */
struct i49_driver {
    struct route48_driver row;
    int (*present)(void *,uint64_t,uint64_t,struct i49_receipt *);
    uint64_t (*owner)(const void *);
};
struct i49_queue {
    struct route48 route;
    struct i49_driver driver;
    struct i49_event slots[I49_CAPACITY];
    struct i49_event retry;
    uint64_t generation,owner,accepted,consumed,painted;
    unsigned head,count,peak,inside,closing,closed;
    int fault;
};
/* Open a new zeroed queue after attachment. No reuse across generations.
 * An error with a nonzero queue generation means the service holds a
 * reference. Retire it on the original owner after isolating old events. */
int i49_open(struct i49_queue *,const struct fl_api *,const struct i49_driver *,
             uint64_t owner,uint64_t generation,unsigned slop,unsigned limit_ms);
/* SM_OK copies the event. On SM_BUSY retain it upstream with the same ID.
 * Use close for teardown. Normal Back key transitions remain T48_KEY. */
int i49_post(struct i49_queue *,const struct i49_event *);
/* At most one input or pending refresh per step. Call frame from the
 * normal UI frame boundary. Neither function polls or creates releases. */
int i49_step(struct i49_queue *,uint64_t generation);
int i49_frame(struct i49_queue *,uint64_t generation);
int i49_clear(struct i49_queue *,uint64_t generation);
int i49_close(struct i49_queue *,uint64_t generation,int source_stopped,int old_events_isolated);
#endif
