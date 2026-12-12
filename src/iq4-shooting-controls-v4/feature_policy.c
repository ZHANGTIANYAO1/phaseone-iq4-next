#include "feature_policy.h"
#include <stddef.h>
_Static_assert(sizeof(unsigned)==4 && ATOMIC_INT_LOCK_FREE==2,
               "Native controls require lock-free32bit flag words");
static int valid(const struct fp_context *c,unsigned id) {return c && id<FP_COUNT;}
int fp_init(struct fp_context *c,uint32_t configurable,uint32_t effective,uint32_t known,
            const struct fp_backend *backend) {
 if(!c || (configurable&~FP_ALL) || (known&~FP_ALL) || (effective&~known))return FP_INVALID;
 c->configurable_mask=configurable;c->initial_read_error_mask=0;
 c->backend=backend?*backend:(struct fp_backend){0};uint32_t desired=FP_DEFAULTS;
 for(unsigned id=0;id<FP_COUNT;id++) {
  if(!(FP_ALL&FP_BIT(id)))continue;
  int value=-1;int rc=c->backend.read?c->backend.read(c->backend.context,id,&value):FP_MISSING;
  if(!rc && (value==0 || value==1)) {
   if(value)desired|=FP_BIT(id);else desired&=~FP_BIT(id);
  } else if(rc!=FP_MISSING)c->initial_read_error_mask|=FP_BIT(id);
 }
 atomic_init(&c->desired,desired);atomic_init(&c->effective,effective);atomic_init(&c->effective_known,known);
 atomic_init(&c->last_store_error,0);atomic_init(&c->last_apply_error,0);return FP_OK;
}
int fp_get_desired(const struct fp_context *c,unsigned id,int *value) {
 if(!valid(c,id) || !value)return FP_INVALID;
 if(id==FP_RESERVED_STARTUP)return FP_UNAVAILABLE;
 *value=!!(atomic_load_explicit(&c->desired,memory_order_acquire)&FP_BIT(id));return FP_OK;
}
int fp_get_effective(const struct fp_context *c,unsigned id,int *value) {
 if(!valid(c,id) || !value)return FP_INVALID;
 if(id==FP_RESERVED_STARTUP)return FP_UNAVAILABLE;
 if(!(atomic_load_explicit(&c->effective_known,memory_order_acquire)&FP_BIT(id)))return FP_UNKNOWN;
 *value=!!(atomic_load_explicit(&c->effective,memory_order_acquire)&FP_BIT(id));return FP_OK;
}
uint32_t fp_known_effective(const struct fp_context *c) {
 return c?atomic_load_explicit(&c->effective_known,memory_order_acquire)&FP_ALL:0;
}
int fp_ack_effective(struct fp_context *c,unsigned id,int observed) {
 if(!valid(c,id) || (observed!=0 && observed!=1))return FP_INVALID;
 if(!fp_is_configurable(c,id))return FP_UNAVAILABLE;
 if(observed)atomic_fetch_or_explicit(&c->effective,FP_BIT(id),memory_order_release);
 else atomic_fetch_and_explicit(&c->effective,~FP_BIT(id),memory_order_release);
 atomic_fetch_or_explicit(&c->effective_known,FP_BIT(id),memory_order_release);return FP_OK;
}
int fp_forget_effective(struct fp_context *c,unsigned id) {
 if(!valid(c,id))return FP_INVALID;if(!fp_is_configurable(c,id))return FP_UNAVAILABLE;
 atomic_fetch_and_explicit(&c->effective_known,~FP_BIT(id),memory_order_release);return FP_OK;
}
int fp_is_configurable(const struct fp_context *c,unsigned id) {
 return valid(c,id) && id!=FP_RESERVED_STARTUP && !!(c->configurable_mask&FP_BIT(id));
}
int fp_request(struct fp_context *c,unsigned id,int desired) {
 if(!valid(c,id) || (desired!=0 && desired!=1))return FP_INVALID;
 if(!fp_is_configurable(c,id))return FP_UNAVAILABLE;
 uint32_t before=atomic_load_explicit(&c->desired,memory_order_acquire);
 if(!!(before&FP_BIT(id))==desired)return FP_OK;
 if(!c->backend.write)return FP_NO_BACKEND;
 int rc=c->backend.write(c->backend.context,id,desired);
 atomic_store_explicit(&c->last_store_error,rc,memory_order_release);
 if(rc)return rc;
 uint32_t after=desired?before|FP_BIT(id):before&~FP_BIT(id);
 atomic_store_explicit(&c->desired,after,memory_order_release);return FP_OK;
}
uint32_t fp_pending(const struct fp_context *c) {
 if(!c)return 0;
 return (atomic_load_explicit(&c->desired,memory_order_acquire)^
         atomic_load_explicit(&c->effective,memory_order_acquire))&fp_known_effective(c)&FP_ALL;
}
enum fp_stage fp_required_stage(unsigned id) {
 if(id>=FP_COUNT || id==FP_RESERVED_STARTUP)return (enum fp_stage)-1;
 if(id==FP_USB_NCM)return FP_BOOT_STAGE;
 if(id==FP_PREVIEW_STABILIZATION)return FP_FRAME_BOUNDARY;
 if(id==FP_PHOTO_STABILIZATION)return FP_STILL_BOUNDARY;
 return FP_RUNNING_STAGE;
}
int fp_apply(struct fp_context *c,unsigned id,enum fp_stage stage,
             fp_apply_fn apply,void *opaque) {
 if(!valid(c,id) || !apply || stage<FP_BOOT_STAGE || stage>FP_STILL_BOUNDARY)return FP_INVALID;
 if(!fp_is_configurable(c,id))return FP_UNAVAILABLE;
 if((fp_known_effective(c)&FP_BIT(id)) && !(fp_pending(c)&FP_BIT(id)))return FP_OK;
 enum fp_stage required=fp_required_stage(id);
 if(required==FP_BOOT_STAGE && stage!=FP_BOOT_STAGE)return FP_RESTART_REQUIRED;
 if(required==FP_FRAME_BOUNDARY && stage!=FP_FRAME_BOUNDARY)return FP_NEEDS_FRAME_BOUNDARY;
 if(required==FP_STILL_BOUNDARY && stage!=FP_STILL_BOUNDARY)return FP_NEEDS_STILL_BOUNDARY;
 int desired;fp_get_desired(c,id,&desired);
 int rc=apply(opaque,id,desired);
 atomic_store_explicit(&c->last_apply_error,rc,memory_order_release);
 if(rc)return rc;
 /* Record the exact value actually applied, even if a later UI request
  * changed desired during the component callback. The newer request remains
  * pending and will be applied on its next allowed boundary. */
 return fp_ack_effective(c,id,desired);
}
int fp_menu_get(void *context,unsigned id,int *desired) {return fp_get_desired(context,id,desired);}
int fp_menu_set(void *context,unsigned id,int desired) {return fp_request(context,id,desired);}
