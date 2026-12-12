#ifndef IQ48_UI_H
#define IQ48_UI_H
#include "../menu47/owner47.h"
/* In-process service for a trusted, serialized UI owner only. Keep live,
 * callbacks and context pinned through retire. Never persist pointers.
 * A successful delivery consumes one event, regardless of refresh status. */
#define IQ48_GET_UI 0x534d020bu
#define IQ48_VERSION 1u
struct iq48_result {uint32_t pending; int32_t refresh;};
struct iq48_ui {
    uint32_t version,bytes,binding_bytes,live_bytes;
    int (*bind)(const struct iq47_binding *);
    int (*deliver)(uint64_t,void *,struct iq48_result *);
    int (*idle)(uint64_t,struct iq48_result *);
    int (*retire)(uint64_t);
};
struct iq48_query {
    uint32_t abi,bytes;
    uint64_t generation;
    uint32_t version,table_bytes;
    const struct iq48_ui *result;
};
_Static_assert(sizeof(struct iq48_query)==32 && sizeof(struct iq48_ui)==48 &&
               sizeof(struct iq48_result)==8,"LP64 ABI");
static inline int iq48_acquire(const struct fl_api *a,uint64_t gen,const struct iq48_ui **out) {
    if (!out) return SM_INVALID;
    *out=0;
    if (!a || a->magic!=FL_MAGIC || a->abi!=FL_ABI || a->bytes!=sizeof *a ||
        !a->invoke || !gen) return SM_INVALID;
    struct iq48_query q={SM_ABI,sizeof q,gen,IQ48_VERSION,sizeof(struct iq48_ui),0};
    int rc=(int)(intptr_t)a->invoke(IQ48_GET_UI,(uintptr_t)&q,sizeof q,0,0,0,0,0);
    if (rc) return rc;
    const struct iq48_ui *t=q.result;
    if (!t || t->version!=IQ48_VERSION || t->bytes!=sizeof *t ||
        t->binding_bytes!=sizeof(struct iq47_binding) || t->live_bytes!=sizeof(struct iq47_live) ||
        !t->bind || !t->deliver || !t->idle || !t->retire) return SM_PROFILE;
    *out=t;
    return SM_OK;
}
#endif
