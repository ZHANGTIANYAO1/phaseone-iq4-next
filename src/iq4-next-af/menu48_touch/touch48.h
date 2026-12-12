#ifndef TOUCH48_H
#define TOUCH48_H
#include <stdint.h>
/* Single UI owner. Authoritative post-event masks and stable contact slots.
 * hit is a semantic row from current layout hit testing; 0 outside.
 * One strictly ordered session. Bind a fresh zeroed object per generation. */
enum t48_kind { T48_DOWN=1,T48_MOVE,T48_UP,T48_SCROLL,T48_CANCEL,
                T48_KEY,T48_BACK,T48_LEAVE,T48_IDLE };
enum t48_row { T48_NONE=0,T48_PHOTO=4,T48_NR=5 };
struct t48_event {
    uint64_t generation,seq,ms;
    unsigned kind,bit,contacts,keys,hit;
    int x,y;
};
struct t48 {
    uint64_t generation,seq,ms,start;
    unsigned active,blocked,contacts,keys,hit,slop,limit_ms,ended;
    int x,y;
};
/* Initial bind requires a quiescent menu. Retire on lost ordering or exit. */
int t48_bind(struct t48 *,uint64_t generation,unsigned slop,unsigned limit_ms);
int t48_step(struct t48 *,const struct t48_event *);
int t48_settled(const struct t48 *);
#endif
