#ifndef IQ45_UI_H
#define IQ45_UI_H
#include "../menu44_stream/stream.h"
#include "locale44.h"

/* Optional ABI for a serialized user-interface host. Each host supplies its
 * own input, views, delivery callbacks and display tick. All addresses are
 * process-local. Never serialize a request, a reply or the table. */
#define IQ45_GET_UI 0x534d0208u
#define IQ45_UI_VERSION 1u
struct iq45_ui {
    uint32_t version,bytes;
    uint32_t queue_bytes,input_bytes,session_bytes,source_bytes;
    uint32_t binding_bytes,target_bytes;
    __typeof__(&q44_open) open;
    __typeof__(&q44_start) start;
    __typeof__(&q44_capture) capture;
    __typeof__(&q44_emit) emit;
    __typeof__(&q44_turn) turn;
    __typeof__(&q44_post) post;
    __typeof__(&q44_step) step;
    __typeof__(&q43_close) close;
    __typeof__(&q43_admit) admit;
    __typeof__(&iq42_ack) ack;
    int (*bind)(struct iq42_session *,const struct iq42_binding *,const struct fl_api *);
};
struct iq45_query {
    uint32_t abi,bytes;
    uint64_t attachment;
    uint32_t version,table_bytes;
    const struct iq45_ui *result;
};
_Static_assert(sizeof(struct iq45_query)==32 && sizeof(struct iq45_ui)==120,"LP64 query");
static inline int iq45_valid(const struct iq45_ui *a) {
    return a && a->version==IQ45_UI_VERSION && a->bytes==sizeof *a &&
        a->queue_bytes==sizeof(struct q44_queue) && a->input_bytes==sizeof(struct q44_input) &&
        a->session_bytes==sizeof(struct iq42_session) && a->source_bytes==sizeof(struct iq42_source) &&
        a->binding_bytes==sizeof(struct iq42_binding) && a->target_bytes==sizeof(struct q43_target) &&
        a->open && a->start && a->capture && a->emit && a->turn && a->post &&
        a->step && a->close && a->admit && a->ack && a->bind;
}
static inline int iq45_acquire(const struct fl_api *a,uint64_t attachment,const struct iq45_ui **table) {
    if (!table) return SM_INVALID;
    *table=0;
    if (!a || a->magic!=FL_MAGIC || a->abi!=FL_ABI || a->bytes!=sizeof *a ||
        !a->invoke || !attachment) return SM_INVALID;
    struct iq45_query q={SM_ABI,sizeof q,attachment,IQ45_UI_VERSION,sizeof(struct iq45_ui),0};
    int rc=(int)(intptr_t)a->invoke(IQ45_GET_UI,(uintptr_t)&q,sizeof q,0,0,0,0,0);
    if (rc!=SM_OK) return rc;
    if (!iq45_valid(q.result)) return SM_PROFILE;
    *table=q.result;
    return SM_OK;
}
#endif
