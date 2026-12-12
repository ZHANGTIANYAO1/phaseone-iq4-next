#include "settings.h"
#include "../iq4-shooting-controls-v4/shooting_files.h"
#include <pthread.h>
#include <stdlib.h>

struct iq4_settings {
    struct shooting_files_v4 storage;
    struct fp_context policy;
    pthread_mutex_t lock;
    atomic_uint_fast64_t published;
    uint64_t session, owner_epoch[FP_COUNT];
    uint32_t ready, applying;
};
static atomic_uint_fast64_t sessions=ATOMIC_VAR_INIT(0);
enum { REQUESTED=0, READY=8, OBSERVED=16, KNOWN=24, PENDING=32, CONFIGURABLE=40, ADMITTED=48, ERRORS=56 };
#define WARN (UINT64_C(1)<<63)

static void publish(struct iq4_settings *s)
{
    uint32_t requested=atomic_load_explicit(&s->policy.desired,memory_order_acquire)&FP_ALL;
    uint32_t observed=atomic_load_explicit(&s->policy.effective,memory_order_acquire)&FP_ALL;
    uint32_t known=fp_known_effective(&s->policy);
    uint32_t admitted=requested&s->ready&s->policy.configurable_mask&~s->policy.initial_read_error_mask;
    uint64_t word=(uint64_t)requested<<REQUESTED | (uint64_t)s->ready<<READY |
        (uint64_t)observed<<OBSERVED | (uint64_t)known<<KNOWN |
        (uint64_t)((requested^observed)&known)<<PENDING |
        (uint64_t)s->policy.configurable_mask<<CONFIGURABLE | (uint64_t)admitted<<ADMITTED |
        (uint64_t)s->policy.initial_read_error_mask<<ERRORS;
    if(fp_file_backend_warning(&s->storage.files)) word|=WARN;
    atomic_store_explicit(&s->published,word,memory_order_release);
}

int iq4_settings_open(struct iq4_settings **out,const char *mode,const char *state,
    uint32_t configurable,uint32_t ready)
{
    if(!out || (configurable&~FP_ALL) || (ready&~configurable))return FP_INVALID;
    struct iq4_settings *s=calloc(1,sizeof(*s));
    if(!s)return FP_INVALID;
    int result=shooting_files_v4_open(&s->storage,mode,state);
    if(result){free(s);return result;}
    if(pthread_mutex_init(&s->lock,NULL)){shooting_files_v4_close(&s->storage);free(s);return FP_INVALID;}
    struct fp_backend backend=shooting_files_v4_callbacks(&s->storage);
    result=fp_init(&s->policy,configurable,0,0,&backend);
    uint_fast64_t old=atomic_load_explicit(&sessions,memory_order_relaxed);
    if(!result){
        do{
            if(old==UINT64_MAX){result=FP_INVALID;break;}
        }while(!atomic_compare_exchange_weak_explicit(&sessions,&old,old+1,memory_order_relaxed,memory_order_relaxed));
    }
    if(result){pthread_mutex_destroy(&s->lock);shooting_files_v4_close(&s->storage);free(s);return result;}
    s->session=old+1;s->ready=ready;
    atomic_init(&s->published,0);publish(s);*out=s;return FP_OK;
}

void iq4_settings_close(struct iq4_settings *s)
{
    if(!s)return;
    shooting_files_v4_close(&s->storage);pthread_mutex_destroy(&s->lock);free(s);
}

struct iq4_settings_view iq4_settings_snapshot(const struct iq4_settings *s)
{
    if(!s)return(struct iq4_settings_view){0};
    uint64_t word=atomic_load_explicit(&s->published,memory_order_acquire);
    return(struct iq4_settings_view){s->session,(uint32_t)(word>>REQUESTED)&FP_ALL,
        (uint32_t)(word>>READY)&FP_ALL,(uint32_t)(word>>OBSERVED)&FP_ALL,
        (uint32_t)(word>>KNOWN)&FP_ALL,(uint32_t)(word>>PENDING)&FP_ALL,
        (uint32_t)(word>>CONFIGURABLE)&FP_ALL,(uint32_t)(word>>ADMITTED)&FP_ALL,
        (uint32_t)(word>>ERRORS)&FP_ALL,!!(word&WARN)};
}

int iq4_settings_request(struct iq4_settings *s,unsigned id,int desired)
{
    if(!s)return FP_INVALID;
    pthread_mutex_lock(&s->lock);
    int result=fp_request(&s->policy,id,desired);
    publish(s);pthread_mutex_unlock(&s->lock);return result;
}

int iq4_settings_ready(struct iq4_settings *s,uint32_t ready)
{
    if(!s)return FP_INVALID;
    pthread_mutex_lock(&s->lock);
    int result=FP_INVALID;
    if(!(ready&~s->policy.configurable_mask)){
        uint32_t changed=s->ready^ready;
        bool exhausted=false;
        for(unsigned id=0;id<FP_COUNT;++id)
            if((changed&FP_BIT(id)) && s->owner_epoch[id]==UINT64_MAX)exhausted=true;
        if(!exhausted){
            for(unsigned id=0;id<FP_COUNT;++id)if(changed&FP_BIT(id)){
                ++s->owner_epoch[id];fp_forget_effective(&s->policy,id);
            }
            s->ready=ready;result=FP_OK;
        }
    }
    publish(s);pthread_mutex_unlock(&s->lock);return result;
}

int iq4_settings_observe(struct iq4_settings *s,unsigned id,int observed)
{
    if(!s)return FP_INVALID;
    pthread_mutex_lock(&s->lock);
    int result=(id<FP_COUNT && (s->applying&FP_BIT(id)))?IQ4_SETTINGS_BUSY:
        fp_ack_effective(&s->policy,id,observed);
    publish(s);pthread_mutex_unlock(&s->lock);return result;
}

int iq4_settings_forget(struct iq4_settings *s,unsigned id)
{
    if(!s || id>=FP_COUNT)return FP_INVALID;
    pthread_mutex_lock(&s->lock);
    int result=s->owner_epoch[id]==UINT64_MAX?FP_INVALID:fp_forget_effective(&s->policy,id);
    if(!result)++s->owner_epoch[id];
    publish(s);pthread_mutex_unlock(&s->lock);return result;
}

int iq4_settings_apply(struct iq4_settings *s,unsigned id,enum fp_stage stage,fp_apply_fn action,void *context)
{
    if(!s || !action || id>=FP_COUNT || stage<FP_BOOT_STAGE || stage>FP_STILL_BOUNDARY)return FP_INVALID;
    pthread_mutex_lock(&s->lock);
    int result=FP_UNAVAILABLE,desired=0;
    uint64_t epoch=0;
    uint32_t bit=FP_BIT(id);
    if(!fp_is_configurable(&s->policy,id))goto early;
    result=IQ4_SETTINGS_BUSY;
    if(s->applying&bit)goto early;
    result=FP_OK;
    if((fp_known_effective(&s->policy)&bit) && !(fp_pending(&s->policy)&bit))goto early;
    enum fp_stage required=fp_required_stage(id);
    if(required!=FP_RUNNING_STAGE && stage!=required){
        result=required==FP_BOOT_STAGE?FP_RESTART_REQUIRED:
            required==FP_FRAME_BOUNDARY?FP_NEEDS_FRAME_BOUNDARY:FP_NEEDS_STILL_BOUNDARY;
        goto early;
    }
    fp_get_desired(&s->policy,id,&desired);
    if(desired && !(s->ready&bit)){result=FP_UNAVAILABLE;goto early;}
    s->applying|=bit;epoch=s->owner_epoch[id];
    pthread_mutex_unlock(&s->lock);
    result=action(context,id,desired);
    pthread_mutex_lock(&s->lock);
    s->applying&=~bit;
    atomic_store_explicit(&s->policy.last_apply_error,result,memory_order_release);
    if(result || epoch!=s->owner_epoch[id]){
        fp_forget_effective(&s->policy,id);
        if(!result)result=FP_UNKNOWN;
    }else result=fp_ack_effective(&s->policy,id,desired);
early:
    publish(s);pthread_mutex_unlock(&s->lock);return result;
}

bool iq4_settings_capture(struct iq4_settings_view view,uint64_t capture_id,struct iq4_settings_capture *out)
{
    if(!view.session || !capture_id || !out)return false;
    *out=(struct iq4_settings_capture){view.session,capture_id,view.admitted};return true;
}

uint32_t iq4_settings_worker_mask(struct iq4_settings_capture captured,struct iq4_settings_view current)
{
    return captured.session && captured.capture_id && captured.session==current.session?
        captured.captured_mask&current.admitted&FP_BIT(FP_PHOTO_STABILIZATION):0;
}

#ifdef IQ4_SETTINGS_TESTING
void iq4_settings_test_fail_store(struct iq4_settings *s,unsigned stage)
{
    pthread_mutex_lock(&s->lock);fp_file_backend_fail_once(&s->storage.files,stage);pthread_mutex_unlock(&s->lock);
}
#endif
