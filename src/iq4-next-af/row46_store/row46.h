#ifndef IQ4_ROW46_H
#define IQ4_ROW46_H
#include "guard45.h"

/* One serialized UI owner. The immutable API and store must outlive all calls.
 * Bind outside dispatch. Stop readers before unbinding or closing the store.
 * Preference changes do not authorize processing. Only the calibrated host
 * may arm the same store through guard45_arm after a successful commit. */
struct row46 {
    const struct guard45_api *api;
    struct nr45 *store;
    unsigned busy;
};
#ifdef __cplusplus
extern "C" {
#endif
int row46_init(struct row46 *,const struct guard45_api *,struct nr45 *);
int row46_set(struct row46 *,int enabled);
struct nr45_view row46_snapshot(const struct row46 *);
#ifdef __cplusplus
}
#endif
#endif
