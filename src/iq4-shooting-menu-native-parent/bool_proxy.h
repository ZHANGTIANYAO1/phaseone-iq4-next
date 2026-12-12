#ifndef IQ4_SHOOTING_BOOL_PROXY_H
#define IQ4_SHOOTING_BOOL_PROXY_H
#include <stddef.h>
#include <stdint.h>
/* Candidate proxy for exact native Get+0x40 / Set+0x48 calls only. This
 * is not a vendor BoolDataEvent and must not enter vendor RTTI/subscription
 * APIs. Every operation is serialized by the captured native UI owner. */
typedef int (*fm_get)(void *context,unsigned id,int *desired);
typedef int (*fm_set)(void *context,unsigned id,int desired);
typedef int (*fm_available)(void *context,unsigned id);
struct fm_bool;
struct fm_vtable {
 void (*reserved[8])(void);
 int (*get)(struct fm_bool *);
 void (*set)(struct fm_bool *,int);
};
struct fm_bool {
 const struct fm_vtable *vtable;
 void *context;fm_get get;fm_set set;unsigned id;int last_status;
 fm_available available;
};
int fm_init(struct fm_bool *,void *context,unsigned id,fm_get,fm_set);
int fm_native_get(struct fm_bool *);
void fm_native_set(struct fm_bool *,int desired);
int fm_bind_available(struct fm_bool *,fm_available);
#endif
