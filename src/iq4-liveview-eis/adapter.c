#include "adapter.h"
#include "../iq4-imagewarp/warp.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

struct lve_frame {
    atomic_uint references;
    struct lve_plan plan;
    uint64_t software_frame_id;
    lve_free_fn deallocate;
    void *allocator_context;
    _Alignas(16) uint8_t pixels[];
};

static int add_size(size_t a,size_t b,size_t *out) {
    if (a>SIZE_MAX-b) return LVE_CAPACITY;
    *out=a+b; return LVE_OK;
}
static int mul_size(size_t a,size_t b,size_t *out) {
    if (a && b>SIZE_MAX/a) return LVE_CAPACITY;
    *out=a*b; return LVE_OK;
}
static int source_valid(const struct lve_locked_source *s) {
    size_t row,required;
    if (!s || !s->pixels || !s->width || !s->height ||
        s->width>16384 || s->height>16384 || !s->unlock) return LVE_INVALID;
    if (mul_size(s->width,3,&row) || s->stride<row ||
        s->stride>0x40000000ul || mul_size(s->height-1,s->stride,&required) ||
        add_size(required,row,&required) || s->capacity<required ||
        (uintptr_t)s->pixels>UINTPTR_MAX-required) return LVE_CAPACITY;
    return LVE_OK;
}
int lve_adopt_locked(struct lve_locked_source *s,const uint8_t *pixels,
    size_t capacity,uint32_t width,uint32_t height,size_t stride,
    uint64_t id,lve_unlock_fn unlock,void *context) {
    if (!s) return LVE_INVALID;
    if (s->held) return LVE_STATE;
    struct lve_locked_source next={pixels,capacity,stride,width,height,id,unlock,context,1};
    int rc=source_valid(&next);
    if (rc) return rc;
    *s=next; return LVE_OK;
}
int lve_unlock_source(struct lve_locked_source *s) {
    if (!s || !s->held || !s->unlock) return LVE_STATE;
    lve_unlock_fn fn=s->unlock; void *context=s->unlock_context;
    memset(s,0,sizeof(*s)); fn(context); return LVE_OK;
}
int lve_plan_rgb8(uint32_t w,uint32_t h,uint32_t dw,struct lve_plan *out) {
    if (!out || !w || !h || !dw || w>16384 || h>16384 || dw>16384) return LVE_INVALID;
    struct lve_plan p={0}; size_t loads,index,object_bytes=offsetof(struct lve_frame,pixels);
    p.width=w; p.height=h; p.display_width=dw;
    /* Original always preloads8, even when no output remains after an exact
     * group. Its phase recurrence samples floor(i*w/dw). All products checked. */
    loads=8*((size_t)dw/8+1);
    if (mul_size(loads-1,w,&index)) return LVE_CAPACITY;
    index/=dw;
    if (add_size(index,1,&index) || mul_size(index,3,&p.prefetch_row_bytes) ||
        mul_size(w,3,&p.row_bytes) || mul_size(p.row_bytes,h,&p.payload_bytes)) return LVE_CAPACITY;
    if (p.payload_bytes>UINT32_MAX || p.row_bytes>UINT32_MAX) return LVE_CAPACITY;
    p.tail_bytes=p.prefetch_row_bytes>p.row_bytes?p.prefetch_row_bytes-p.row_bytes:0;
    if (add_size(p.payload_bytes,p.tail_bytes,&p.pixel_allocation_bytes) ||
        add_size(object_bytes,p.pixel_allocation_bytes,&p.total_allocation_bytes)) return LVE_CAPACITY;
    *out=p; return LVE_OK;
}
static void *default_allocate(void *ctx,size_t n) { (void)ctx; return malloc(n); }
static void default_deallocate(void *ctx,void *p) { (void)ctx; free(p); }
int lve_prepare(const struct lve_locked_source *s,const int32_t H[9],uint32_t dw,
    size_t budget,const struct lve_allocator *a,struct lve_frame **out) {
    if (!out || !H) return LVE_INVALID;
    if (*out) return LVE_STATE;
    if (!s || !s->held) return LVE_STATE;
    int rc=source_valid(s); if (rc) return rc;
    struct lve_plan p;
    rc=lve_plan_rgb8(s->width,s->height,dw,&p); if (rc) return rc;
    if (p.total_allocation_bytes>budget) return LVE_CAPACITY;
    struct lve_allocator allocation={default_allocate,default_deallocate,NULL};
    if (a) { if (!a->allocate || !a->deallocate) return LVE_INVALID; allocation=*a; }
    struct lve_frame *f=allocation.allocate(allocation.context,p.total_allocation_bytes);
    if (!f) return LVE_NOMEM;
    /* Reject overlapping/overflowing ranges before initializing any byte.
     * A custom allocator still must obey malloc alignment/ownership rules. */
    size_t sr=(s->height-1)*s->stride+(size_t)s->width*3;
    uintptr_t fp=(uintptr_t)f,sp=(uintptr_t)s->pixels;
    if (fp%_Alignof(struct lve_frame) || fp>UINTPTR_MAX-p.total_allocation_bytes ||
        (fp<sp+sr && sp<fp+p.total_allocation_bytes)) {
        allocation.deallocate(allocation.context,f); return LVE_INVALID;
    }
    atomic_init(&f->references,1); f->plan=p; f->software_frame_id=s->software_frame_id;
    f->deallocate=allocation.deallocate; f->allocator_context=allocation.context;
    memset(f->pixels,0,p.pixel_allocation_bytes);
    rc=iw_warp_u8(s->pixels,s->capacity,s->width,s->height,s->stride,
                  f->pixels,p.payload_bytes,p.row_bytes,3,H);
    if (rc) { allocation.deallocate(allocation.context,f); return LVE_WARP; }
    *out=f; return LVE_OK;
}
static void drop(struct lve_frame *f) {
    if (atomic_fetch_sub_explicit(&f->references,1,memory_order_acq_rel)==1)
        f->deallocate(f->allocator_context,f);
}
int lve_borrow(struct lve_frame *f,struct lve_view *v) {
    if (!f || !v) return LVE_INVALID;
    if (v->_frame) return LVE_STATE;
    unsigned refs=atomic_load_explicit(&f->references,memory_order_relaxed);
    do {
        if (!refs || refs==UINT_MAX) return LVE_STATE;
    } while (!atomic_compare_exchange_weak_explicit(&f->references,&refs,refs+1,
                 memory_order_relaxed,memory_order_relaxed));
    *v=(struct lve_view){f->pixels,f->plan.payload_bytes,f->plan.pixel_allocation_bytes,
        f->plan.row_bytes,f->plan.tail_bytes,f->plan.width,f->plan.height,
        f->plan.display_width,f->software_frame_id,f};
    return LVE_OK;
}
int lve_release_owner(struct lve_frame **f) {
    if (!f || !*f) return LVE_STATE;
    struct lve_frame *owned=*f; *f=NULL; drop(owned); return LVE_OK;
}
int lve_release_view(struct lve_view *v) {
    if (!v || !v->_frame) return LVE_STATE;
    struct lve_frame *owned=v->_frame; memset(v,0,sizeof(*v)); drop(owned); return LVE_OK;
}
