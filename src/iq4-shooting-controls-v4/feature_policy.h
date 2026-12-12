#ifndef IQ4_CUSTOM_FEATURE_POLICY_H
#define IQ4_CUSTOM_FEATURE_POLICY_H
#include <stdatomic.h>
#include <stdint.h>

enum fp_id { FP_USB_NCM=0,FP_RESERVED_STARTUP=1,FP_PREVIEW_STABILIZATION=2,
             FP_CAPTURE_SOUNDS=3,FP_PHOTO_STABILIZATION=4,FP_COUNT=5 };
#define FP_VISIBLE_COUNT 4u
#define FP_BIT(id) (1u<<(id))
#define FP_ALL (FP_BIT(FP_USB_NCM)|FP_BIT(FP_PREVIEW_STABILIZATION)|FP_BIT(FP_CAPTURE_SOUNDS)|FP_BIT(FP_PHOTO_STABILIZATION))
/* Startup artwork is FIXED and excluded from this policy. Stable ID1 is
 * retired; wire files may preserve its opaque bit but no API consumes it. */
#define FP_DEFAULTS FP_BIT(FP_USB_NCM)
enum fp_stage { FP_BOOT_STAGE,FP_FRAME_BOUNDARY,FP_RUNNING_STAGE,FP_STILL_BOUNDARY };
enum fp_result { FP_OK=0,FP_MISSING=-1,FP_INVALID=-2,FP_UNAVAILABLE=-3,
 FP_NO_BACKEND=-4,FP_RESTART_REQUIRED=-5,FP_NEEDS_FRAME_BOUNDARY=-6,FP_UNKNOWN=-7,FP_NEEDS_STILL_BOUNDARY=-8 };
struct fp_backend {
 void *context;
 /* read returns FP_MISSING for no saved choice,0 for an exact boolean. */
 int (*read)(void *context,unsigned id,int *desired);
 /* Successful return means the atomic persistent write completed. The
  * native menu activation ignores setter return, so failed writes MUST NOT
  * update the desired value read back by the menu. */
 int (*write)(void *context,unsigned id,int desired);
};
struct fp_context {
 uint32_t configurable_mask;
 atomic_uint desired,effective,effective_known;
 atomic_int last_store_error,last_apply_error;
 uint32_t initial_read_error_mask;
 struct fp_backend backend;
};
typedef int (*fp_apply_fn)(void *context,unsigned id,int desired);
/* Initialize while all readers/consumers are quiescent. configurable_mask
 * describes actual wired controls, not research prototypes. effective_mask
 * is supplied by the real running components, never guessed from storage.
 * Unknown bits require effective_mask0 there. get_effective returns UNKNOWN
 * without touching output; pending excludes unknown states. Marking unknown
 * again invalidates earlier runtime knowledge without changing preference.
 * Shared guard/backend-callback ABI intentionally matches the frozen generic
 * file backend header. Include this header before legacy file_backend.h.
 * Native UI requests are serialized; independent component consumers use
 * acquire/release state and apply each feature on its owner thread. */
int fp_init(struct fp_context *,uint32_t configurable_mask,
            uint32_t effective_mask,uint32_t known_effective_mask,const struct fp_backend *);
int fp_get_desired(const struct fp_context *,unsigned id,int *value);
int fp_get_effective(const struct fp_context *,unsigned id,int *value);
uint32_t fp_known_effective(const struct fp_context *);
/* Runtime observation only; neither function writes desired or storage.
 * Caller proves observation and serializes it with the feature owner. */
int fp_ack_effective(struct fp_context *,unsigned id,int observed);
int fp_forget_effective(struct fp_context *,unsigned id);
int fp_is_configurable(const struct fp_context *,unsigned id);
int fp_request(struct fp_context *,unsigned id,int desired);
uint32_t fp_pending(const struct fp_context *);
enum fp_stage fp_required_stage(unsigned id);
/* apply must perform the real component action before returning0. EIS caller
 * must additionally establish native source/IO quiescence; a frame boundary
 * enum is a scheduling contract, not an ownership proof. Different consumers
 * may apply different IDs, but serialize calls for the same feature. */
int fp_apply(struct fp_context *,unsigned id,enum fp_stage,
             fp_apply_fn,void *context);
/* Exact signatures consumed by the separate native menu Bool proxy. */
int fp_menu_get(void *context,unsigned id,int *desired);
int fp_menu_set(void *context,unsigned id,int desired);
#endif
