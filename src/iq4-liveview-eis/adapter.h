#ifndef IQ4_LIVEVIEW_PRIVATE_ADAPTER_H
#define IQ4_LIVEVIEW_PRIVATE_ADAPTER_H
#include <stddef.h>
#include <stdint.h>

/* Standalone prototype, RGB8 only. No original camera function is called here.
 * The caller must really hold the vendor frame lock before adopting a lease.
 * Adoption describes that fact; it cannot create a lock in the original App.
 */
enum lve_status { LVE_OK=0, LVE_INVALID=-1, LVE_STATE=-2,
                  LVE_CAPACITY=-3, LVE_NOMEM=-4, LVE_WARP=-5 };
typedef void (*lve_unlock_fn)(void *context);
typedef void *(*lve_alloc_fn)(void *context,size_t bytes);
typedef void (*lve_free_fn)(void *context,void *allocation);
struct lve_allocator { lve_alloc_fn allocate; lve_free_fn deallocate; void *context; };

struct lve_locked_source {
    const uint8_t *pixels;
    size_t capacity,stride;
    uint32_t width,height;
    uint64_t software_frame_id;
    lve_unlock_fn unlock;
    void *unlock_context;
    unsigned held;
};
struct lve_plan {
    size_t row_bytes,payload_bytes,prefetch_row_bytes,tail_bytes;
    size_t pixel_allocation_bytes,total_allocation_bytes;
    uint32_t width,height,display_width;
};
struct lve_frame; /* Private allocation; atomic references, immutable pixels. */
struct lve_view {
    const uint8_t *pixels;
    size_t payload_bytes,readable_bytes,stride,tail_bytes;
    uint32_t width,height,display_width;
    uint64_t software_frame_id;
    struct lve_frame *_frame;
};

/* Zero-initialize a lease before first adoption; never copy a held lease. */
int lve_adopt_locked(struct lve_locked_source *lease,const uint8_t *pixels,
    size_t capacity,uint32_t width,uint32_t height,size_t stride,
    uint64_t software_frame_id,lve_unlock_fn unlock,void *context);
/* Caller calls this after synchronous prepare returns. Exactly one unlock;
 * error/success in prepare leaves the input lease held and caller-owned. */
int lve_unlock_source(struct lve_locked_source *lease);

/* Exact read envelope of the RGB nearest-neighbor row
 * scaler for angle0, start phase0, srcWidth/dstWidth quotient/remainder.
 * Does not cover rotated, clipped-offset, other-format, or different leaves. */
int lve_plan_rgb8(uint32_t width,uint32_t height,uint32_t display_width,
                  struct lve_plan *plan);
/* Same dimensions in/out; packed private RGB8, initialized readable tail.
 * H is a destination-to-source Q16 homography accepted by iw_warp_u8.
 * *out must be NULL. budget includes object + pixel allocation + tail.
 * NULL allocator uses malloc/free; custom allocator must supply both functions.
 */
int lve_prepare(const struct lve_locked_source *source,const int32_t H[9],
    uint32_t display_width,size_t budget,const struct lve_allocator *allocator,
    struct lve_frame **out);
/* Acquire only while caller owns a live owner/view reference. Zero-initialize
 * each view; don't copy a live view. Borrow and release are refcount-safe, but
 * racing a raw pointer against its final release is invalid. */
int lve_borrow(struct lve_frame *frame,struct lve_view *view);
/* Release an owner; views keep output alive until completion/abort releases.
 * Call these on every exit path; each clears the caller's handle. */
int lve_release_owner(struct lve_frame **frame);
int lve_release_view(struct lve_view *view);
#endif
