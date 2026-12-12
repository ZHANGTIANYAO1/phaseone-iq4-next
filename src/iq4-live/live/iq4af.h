#ifndef IQ4AF_SERIES_H
#define IQ4AF_SERIES_H

#include <stddef.h>
#include <stdint.h>
#ifndef IQ4U_PORTRAIT_H
struct iq4u_frame {
    const uint8_t *bgr;
    size_t bytes;
    unsigned width, height, stride;
};
#endif
#ifdef __cplusplus
extern "C" {
#endif
size_t iq4af_workspace_bytes(void);

/* Offline frame consumer. All storage is supplied by the caller. Identifiers
 * are opaque nonzero tokens. Only the caller can validate their provenance.
 * Each sample's optical evidence must be prevalidated in the original clock.
 * The stream and image workspace have one owner and may not alias. */
enum iq4af_replay_status {
    AF_OFF=0, AF_MORE=1, AF_RETURN=3, AF_VERIFIED=4,
    AF_INVALID=-1, AF_BINDING=-2, AF_TIME=-3, AF_NO_TARGET=-4,
    AF_ORDER=-5, AF_WRONG_RETURN=-6, AF_REJECTED=-7, AF_ABORTED=-8
};

struct iq4af_observation {
    uint64_t session, clock, view, subject;
    uint64_t frame, floor_frame;
    /* Earliest motion, earliest and latest settlement, earliest optical
     * exposure, latest end, latest submission. Units are nanoseconds. */
    uint64_t move, settled_lo, settled_hi, captured, exposed, submitted;
    int32_t position;
    uint32_t ordinal, qualified;
};

struct iq4af_review {
    uint64_t frame;
    float x, y, score, level;
    int32_t peak_step;
    unsigned used, returned, selected, radius, inference_count;
};

struct iq4af_run;
size_t iq4af_state_bytes(void);
int iq4af_abort(struct iq4af_run *run,struct iq4af_review *out);
int iq4af_start(struct iq4af_run *run,const struct iq4af_observation *seed,
                 unsigned enabled,unsigned points,int direction,uint64_t max_age_ns,
                 const struct iq4u_frame *image,void *scratch,size_t size,
                 struct iq4af_review *out);
int iq4af_submit(struct iq4af_run *run,const struct iq4af_observation *record,
                  const struct iq4u_frame *image,void *scratch,size_t size,
                  struct iq4af_review *out);
#ifdef __cplusplus
}
#endif
#endif
