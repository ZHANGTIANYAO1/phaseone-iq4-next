#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#endif
#define _XOPEN_SOURCE 700
#include "nr45.h"
#include "../../iq4-feature-file-backend/file_backend.h"
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

int iq4d_nr_read(struct fp_file_backend *,int *);
int iq4d_nr_store(struct fp_file_backend *,int);
_Static_assert(IQ4D_NR==32 && !(IQ4D_NR&FP_ALL),"legacy feature mask");
_Static_assert(ATOMIC_LLONG_LOCK_FREE==2,"atomic snapshots");
enum { ENABLED=1, READY=2, CONFIG=4, INVALID=8, FAILED=16, WARNING=32, SHIFT=8 };
struct nr45 {
    struct fp_file_backend store;
    _Atomic uint64_t published;
    unsigned flags;
    int exists;
};
static _Atomic uint64_t serial;
static uint64_t next_epoch(void){
    uint64_t prev=atomic_load_explicit(&serial,memory_order_relaxed);
    do {
        if(prev==(UINT64_MAX>>SHIFT))return 0;
    }while(!atomic_compare_exchange_weak_explicit(&serial,&prev,prev+1,
                                                 memory_order_relaxed,memory_order_relaxed));
    return prev+1;
}
static void publish(struct nr45 *n){
    uint64_t epoch=atomic_load_explicit(&n->published,memory_order_relaxed)>>SHIFT;
    if(!epoch)epoch=next_epoch();
    if(!epoch)n->flags|=INVALID;
    atomic_store_explicit(&n->published,(epoch<<SHIFT)|n->flags,memory_order_release);
}
static void withdraw_nr(struct nr45 *n){
    /* A prior off/on token cannot become eligible again. */
    uint64_t epoch=next_epoch();
    if(!epoch)n->flags|=INVALID;
    atomic_store_explicit(&n->published,(epoch<<SHIFT)|n->flags,memory_order_release);
}
static int load(struct nr45 *n,int *value){
    struct stat st;
    int rc=iq4d_nr_read(&n->store,value);
    if(rc!=FP_OK)return rc;
    if(fstatat(n->store.state_directory_fd,"high-iso-nr.v1",&st,AT_SYMLINK_NOFOLLOW) ||
       !S_ISREG(st.st_mode) || st.st_nlink!=1)return FP_INVALID;
    return FP_OK;
}
int nr45_open(struct nr45 **out,const char *mode,const char *state,int configurable){
    if(!out)return FP_INVALID;
    *out=NULL;
    const char *leaf=state?strrchr(state,'/'):NULL;
    if(!leaf || (strcmp(leaf+1,"state.v1") && strcmp(leaf+1,"features.v1")) ||
       (configurable!=0 && configurable!=1))return FP_INVALID;
    struct nr45 *n=calloc(1,sizeof *n);
    if(!n)return FP_INVALID;
    int rc=fp_file_backend_open(&n->store,mode,state);
    if(rc){free(n);return rc;}
    int saved=0;
    rc=load(n,&saved);
    n->exists=rc==FP_OK;
    n->flags=(configurable?CONFIG:0)|(n->exists && saved?ENABLED:0)|
              (rc && rc!=FP_MISSING?INVALID:0);
    atomic_init(&n->published,0);
    publish(n);
    *out=n;
    return FP_OK;
}
void nr45_close(struct nr45 *n){
    if(n){fp_file_backend_close(&n->store);free(n);}
}
struct nr45_view nr45_snapshot(const struct nr45 *n){
    if(!n)return (struct nr45_view){0};
    uint64_t w=atomic_load_explicit(&n->published,memory_order_acquire);
    unsigned allow=ENABLED|READY|CONFIG;
    return (struct nr45_view){
        .epoch=w>>SHIFT,.requested=(w&ENABLED)?IQ4D_NR:0,.ready=(w&READY)?IQ4D_NR:0,
        .admitted=(w&(allow|INVALID))==allow?IQ4D_NR:0,.read_errors=(w&INVALID)?IQ4D_NR:0,
        .configurable=(w&(CONFIG|INVALID))==CONFIG,.save_failed=!!(w&FAILED),.sync_warning=!!(w&WARNING)
    };
}
int nr45_ready(struct nr45 *n,int enabled){
    if(!n || (enabled!=0 && enabled!=1))return FP_INVALID;
    if(enabled && (n->flags&(CONFIG|INVALID))!=CONFIG)return FP_UNAVAILABLE;
    if(!!(n->flags&READY)==enabled)return FP_OK;
    n->flags^=READY;
    if(!enabled)withdraw_nr(n);else publish(n);
    return FP_OK;
}
int nr45_request(struct nr45 *n,int enabled){
    if(!n || (enabled!=0 && enabled!=1))return FP_INVALID;
    if((n->flags&(CONFIG|INVALID))!=CONFIG)return FP_UNAVAILABLE;
    int current=0;
    int rc=load(n,&current);
    if((rc && rc!=FP_MISSING) || (rc==FP_OK)!=n->exists || current!=!!(n->flags&ENABLED)){
        n->flags|=INVALID|FAILED;
        withdraw_nr(n);
        return FP_INVALID;
    }
    /* A no-op is not proof that an earlier failed save succeeded. */
    if(current==enabled)return FP_OK;
    rc=iq4d_nr_store(&n->store,enabled);
    if(rc){n->flags|=FAILED;publish(n);return rc;}
    n->exists=1;
    n->flags&=~(ENABLED|FAILED|WARNING);
    if(enabled)n->flags|=ENABLED;
    if(fp_file_backend_warning(&n->store))n->flags|=WARNING;
    if(enabled)publish(n);else withdraw_nr(n);
    return FP_OK;
}
struct nr45_capture nr45_latch(const struct nr45 *n,uint64_t id){
    struct nr45_view w=nr45_snapshot(n);
    return id && w.admitted?(struct nr45_capture){w.epoch,id}:(struct nr45_capture){0};
}
unsigned nr45_allowed(const struct nr45 *n,struct nr45_capture c,uint64_t id){
    struct nr45_view w=nr45_snapshot(n);
    return id && c.id==id && c.epoch && c.epoch==w.epoch?w.admitted:0;
}
#ifdef FP_FILE_TESTING
void nr45_fail_once(struct nr45 *n,unsigned stage){fp_file_backend_fail_once(&n->store,stage);}
#endif
