#ifndef IQ4_MENU43_INGRESS_H
#define IQ4_MENU43_INGRESS_H
#include "../menu43_queue/queue.h"
/* Simulated producer only. A prebound session and disjoint synthetic
 * observed word must be pinned. Update that word only on Q43_POSTED,
 * immediately after this call, before any other action or callback.
 * level=1 is Back, 0 is release. Timers go straight to iq42_turn. */
int q43_ingress(const struct q43_queue *q,uint64_t ticket,
                const struct iq42_session *s,struct iq42_source *src,
                uint64_t prior_stamp,uint64_t level);
#endif
