#ifndef IQ4_STREAM44_H
#define IQ4_STREAM44_H
#include "../menu43_ingress/ingress.h"

/* Serialized events, including complete taps received before the next frame.
 * The producer reports changes with a continuous serial starting at 1. */
enum { Q44_CAP=8, Q44_RESYNC=-6, Q44_EXPIRED=-7, Q44_NO_LIST=-8 };
struct q44_edge { uint64_t level, at; };
struct q44_input {
    uint64_t ticket, word, serial, level, clock, max_age;
    uint32_t head, count, broken, cancelled;
    struct q44_edge ring[Q44_CAP];
    uint64_t pressed_at;
    /* Identity comparisons only. No borrowed pointer is dereferenced later. */
    uintptr_t session_id, queue_id;
};
struct q44_queue {
    struct q43_queue current;
    uint32_t later, stage;
};
/* Zero-initialize both objects and keep them on one UI thread. A distinct
 * session binds its read-only word to &input.word for this ticket only. */
int q44_open(struct q44_queue *,uint64_t ticket,uint64_t generation,uint64_t attachment);
int q44_start(struct q44_input *,uint64_t ticket,uint64_t max_age);
int q44_capture(struct q44_input *,uint64_t ticket,uint64_t serial,uint64_t level,uint64_t now);
int q44_emit(struct q44_input *,uint64_t ticket,struct q44_queue *,
             const struct iq42_session *,struct iq42_source *,uint64_t now);
/* Use for every turn after prebinding, including BUSY retries. Return codes
 * follow iq42_turn except RESYNC/EXPIRED which require a fresh session. */
int q44_turn(struct q44_input *,uint64_t ticket,const struct q44_queue *,
             struct iq42_session *,const struct iq42_binding *,unsigned kind,
             uint64_t stamp,uint64_t now);
int q44_post(struct q44_queue *,uint64_t ticket,unsigned kind);
int q44_step(struct q44_queue *,uint64_t ticket,const struct q43_target *,unsigned frame_tick);
#endif
