#ifndef IQ4_NR45_H
#define IQ4_NR45_H
#include "../../iq4-menu-dec12/adapter.h"
/* One serialized settings owner, lock-free readers. Stop all calls before close.
 * Masks below contain IQ4D_NR or zero, never a bit of the legacy FP_ALL. */
struct nr45;
struct nr45_view {
    uint64_t epoch;
    uint32_t requested,ready,admitted,read_errors;
    int configurable,save_failed,sync_warning;
};
int nr45_open(struct nr45 **out,const char *mode,const char *state,int configurable);
int nr45_request(struct nr45 *,int enabled);
int nr45_ready(struct nr45 *,int enabled);
struct nr45_view nr45_snapshot(const struct nr45 *);
void nr45_close(struct nr45 *);
struct nr45_capture { uint64_t epoch,id; };
struct nr45_capture nr45_latch(const struct nr45 *,uint64_t capture_id);
unsigned nr45_allowed(const struct nr45 *,struct nr45_capture,uint64_t capture_id);
#ifdef FP_FILE_TESTING
void nr45_fail_once(struct nr45 *,unsigned stage);
#endif
#endif
