#include "iq4lv.h"

static inline int live_valid(const struct iq4lv_frame *f) {
    return f && f->rgb && f->width==1024 && f->height==764 && f->stride>=3072 &&
           f->bytes>=3072 && 763<=(f->bytes-3072)/f->stride &&
           f->bytes<=UINTPTR_MAX-(uintptr_t)f->rgb;
}
size_t iq4lv_network_bytes(void);
int iq4lv_network(const struct iq4lv_frame *,void *,size_t,float *);
