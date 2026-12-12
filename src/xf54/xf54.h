#ifndef IQ4_XF54_H
#define IQ4_XF54_H
#include <stdint.h>
/* One zero-initialized gate per serialized recorder/evidence class.
 * Session numbers increase. A clock reset requires a new session.
 * All times are closed intervals on the declared common clock, in ns. */
enum x54_flag { X54_UNKNOWN, X54_NO, X54_YES };
enum x54_reason {
    X54_OK, X54_INPUT, X54_SYNC, X54_PIP, X54_MODEL, X54_IDENTITY,
    X54_DISCRETE, X54_ORDER, X54_EXHAUSTED, X54_STALE, X54_SPAN, X54_NO_TRIAL,
    X54_FIRST
};
struct x54_span { uint64_t lo,hi; };
struct x54_observation {
    uint64_t session,clock,lens;
    struct x54_span coverage;
    uint32_t model;
    /* available requires current, verified identity and enabled counters.
     * continuous covers this span. restart forces a new first trial. */
    uint8_t sync,pip_sleep,available,continuous,restart;
};
struct x54_ticket { uint64_t session,clock,lens,generation; };
struct x54_gate {
    uint64_t session,clock,end,generation,lens,begin,last_trial_end;
    uint8_t active,consumed;
};
enum x54_metric { X54_FOCUS, X54_HIT, X54_POSITION, X54_SHUTTER, X54_COUNT };
enum x54_evidence {
    X54_HALF=1, X54_LOCK=2, X54_RELEASE=4, X54_LIGHT=8, X54_IMAGE=16,
    X54_CALIBRATED=32, X54_BIDIRECTIONAL=64, X54_SETTLED=128, X54_FAILURE=256
};
struct x54_attempt {
    struct x54_ticket ticket;
    /* Existing validated condition IDs. Zero excludes only that metric. */
    uint64_t group[X54_COUNT];
    /* lock envelopes all confirmations, starting at the first. position
     * spans the complete validated bracket through exposure start.
     * All evidence must be matched to this one trial by its producer. */
    struct x54_span half,lock,release,light,position,terminal;
    uint32_t evidence;
};
struct x54_result {
    struct x54_ticket ticket;
    uint64_t group[X54_COUNT];
    uint32_t eligible; /* bit 1u << metric */
};
int x54_observe(struct x54_gate *,const struct x54_observation *,struct x54_ticket *);
int x54_admit(struct x54_gate *,const struct x54_attempt *,struct x54_result *);
#endif
