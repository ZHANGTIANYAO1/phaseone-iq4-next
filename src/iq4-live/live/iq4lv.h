#ifndef IQ4LV_H
#define IQ4LV_H
#include "iq4af.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Only upright, unmirrored 1024x764 RGB24 with byte stride.
 * Caller owns a readable, immutable image until the function returns.
 * Keep all buffers including arguments disjoint. Use a single owner,
 * zero-initialized state and 16-byte aligned state and work storage. */
struct iq4lv_frame {
    const uint8_t *rgb;
    size_t bytes;
    unsigned width,height,stride;
};
struct iq4lv_run;
size_t iq4lv_workspace_bytes(void);
size_t iq4lv_state_bytes(void);
int iq4lv_abort(struct iq4lv_run *,struct iq4af_review *);
/* Single-image diagnostic, no exposure or lens inference. A positive
 * result is only a hint. No output from this call can confirm a sweep. */
int iq4lv_hint(const struct iq4lv_frame *,void *,size_t,struct iq4af_review *);
/* Qualified observations require externally verified time intervals,
 * motion coverage, frame association and a measured lens position.
 * A transport notification or a software frame counter is insufficient. */
int iq4lv_start(struct iq4lv_run *,const struct iq4af_observation *,
                unsigned enabled,unsigned count,int direction,uint64_t max_age_ns,
                const struct iq4lv_frame *,void *,size_t,struct iq4af_review *);
int iq4lv_submit(struct iq4lv_run *,const struct iq4af_observation *,
                 const struct iq4lv_frame *,void *,size_t,struct iq4af_review *);
#ifdef __cplusplus
}
#endif
#endif
