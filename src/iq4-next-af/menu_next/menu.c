/* Host/ARM64 candidate. Input callbacks never write files or notify parents.
 * Caller dispatches the single work item, then polls from a later UI event. */
#define _POSIX_C_SOURCE 200809L
#include "menu.h"
#include "menu_locale.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#define IQ4N_ALL (FP_ALL | IQ4D_NR)
#include "storage.inc"
#include "layout.inc"

static int same_owner(const struct iq4n *c) {
    return c && pthread_equal(c->store->ui,pthread_self()) &&
           (!c->ever_published || owner_ok((struct iq4n *)c));
}
static int ui_status(struct iq4n *c) {
    if (!c) return FMI_INVALID;
    if (!same_owner(c)) return FMI_OWNER;
    if (c->state==FAULT) return FMI_FAULT;
    if (c->notifying || c->state!=ATTACHED) return FMI_BUSY;
    return FMI_OK;
}
static unsigned group(unsigned bit) {
    return bit==FP_BIT(FP_USB_NCM)?IQ4N_NETWORK:IQ4N_CAMERA;
}
static int notify_parent(struct iq4n *c,void *parent) {
    /* attach/detach/pump hold a UI reentry guard for the entire operation.
     * Native code may synchronously read labels or preferences here. */
    if (!c->notifying || !parent || c->state==FAULT) return FMI_BUSY;
    if (c->api.notify(c->api.context,(unsigned char *)parent+0x60)) {
        (void)iq4d_ready(c->store,0);
        c->state=FAULT;
        c->last_refresh=FMI_NATIVE;
        return FMI_NATIVE;
    }
    return FMI_OK;
}
#include "lifecycle.inc"

static int get_row(void *ctx,unsigned id,int *value) {
    struct row *r=ctx;
    if (!r || !value || id!=r->id || !same_owner(r->owner)) return FMI_OWNER;
    struct iq4d_state v=iq4d_snapshot(r->owner->store);
    *value=!!(v.requested & FP_BIT(id));
    return FP_OK;
}
static int available(void *ctx,unsigned id) {
    struct row *r=ctx;
    if (!r || id!=r->id || !same_owner(r->owner)) return 0;
    struct iq4n *c=r->owner;
    return c->state==ATTACHED && !c->pending_bit && (c->configurable&FP_BIT(id)) &&
           !(iq4d_snapshot(c->store).read_errors&FP_BIT(id));
}
static int set_row(void *ctx,unsigned id,int value) {
    struct row *r=ctx;
    if (!r || r->id!=id || (value!=0 && value!=1)) return FMI_INVALID;
    struct iq4n *c=r->owner;
    int status=ui_status(c);
    if (status!=FMI_OK) return status;
    if (c->pending_bit) return FMI_BUSY;
    unsigned bit=FP_BIT(id);
    struct iq4d_state v=iq4d_snapshot(c->store);
    if (!(c->configurable&bit) || (v.read_errors&bit)) return FP_UNAVAILABLE;
    if (c->sequence==UINT64_MAX) return FMI_BUSY;
    status=iq4d_submit(c->store,bit,value);
    if (!status) {
        c->sequence++;
        c->pending_bit=bit;
        c->before=v.requested;
        r->error=0;
    }
    return status;
}

int iq4n_row_enabled(void *item) {
    struct row *r=item?by_item(item):NULL;
    return r && available(r,r->id);
}
const char *iq4n_row_label(void *item,char *out,unsigned cap) {
    if (!out || !cap) return out;
    *out=0;
    struct row *r=item?by_item(item):NULL;
    if (!r || !same_owner(r->owner)) return out;
    struct iq4n *c=r->owner;
    struct iq4d_state v=iq4d_snapshot(c->store);
    unsigned bit=FP_BIT(r->id);
    const char *extra="";
    if (c->state==FAULT) extra=" (control error)";
    else if (v.read_errors&bit) extra=" (settings invalid)";
    else if (!(c->configurable&bit)) extra=" (unavailable)";
    else if (c->pending_bit==bit) extra=" (pending)";
    else if (r->error) extra=" (save failed)";
    else if (c->warning_mask&bit) extra=" (sync warning)";
    else if (r->id==FP_USB_NCM) {
        if (!c->ncm_state) extra=" (state unknown)";
        else if (!!(v.requested&bit)!=(c->ncm_state==1)) extra=" (after restart)";
    } else if ((v.requested&bit) && !(v.admitted&bit)) extra=" (not ready)";
    const char *label=iq4n_locale_feature(r->id);
    const char *suffix=(*extra==' ')?iq4n_locale_text(extra):extra;
    size_t n=strlen(label), m=strlen(suffix);
    /* A short buffer gets a complete name or an empty string, never a
     * partial code point or a suffix that appears to describe another row. */
    if (n>=cap) return out;
    memcpy(out,label,n+1);
    if (m<cap-n) memcpy(out+n,suffix,m+1);
    return out;
}

struct iq4n *iq4n_open(const char *mode,const char *features,const struct fmi_native *api,
                       unsigned configurable) {
    if (!valid_api(api) || (configurable&~IQ4N_ALL)) return NULL;
    struct iq4n *c=NULL;
    size_t bytes=(sizeof(*c)+4095u)&~(size_t)4095u;
    if (posix_memalign((void **)&c,4096,bytes)) return NULL;
    memset(c,0,bytes);
    if (iq4d_open(&c->store,mode,features)) {free(c);return NULL;}
    c->api=*api;
    c->configurable=configurable;
    c->memory_bytes=bytes;
    for (unsigned i=0;i<FMI_ROW_COUNT;i++) {
        struct row *r=c->rows+i;
        r->owner=c;
        r->id=feature_ids[i];
        fm_init(&r->proxy,r,r->id,get_row,set_row);
        fm_bind_available(&r->proxy,available);
    }
    memcpy(c->bool_vtable,api->bool_vtable_with_RTTI16,sizeof(c->bool_vtable));
    putword(c->bool_vtable,16,word(c->bool_vtable,16+8));
    putword(c->bool_vtable,16+0x18,(uintptr_t)iq4n_row_label);
    putword(c->bool_vtable,16+0x60,(uintptr_t)iq4n_row_enabled);
    return c;
}
int iq4n_attach(struct iq4n *c,void *root,void *loader) {
    if (!same_owner(c)) return FMI_OWNER;
    if (c->notifying || c->pending_bit) return FMI_BUSY;
    c->notifying=1;
    int rc=attach_inner(c,root,loader);
    c->notifying=0;
    return rc;
}
const struct iq4d *iq4n_store(const struct iq4n *c) {
    return c?c->store:NULL;
}
static unsigned ready_mask(const struct iq4n *c) {
    return visible_ready(c->store);
}
int iq4n_view(const struct iq4n *c,struct iq4n_view *v) {
    if (!v) return FMI_INVALID;
    *v=(struct iq4n_view){0};
    if (!same_owner(c)) return FMI_OWNER;
    struct iq4d_state s=iq4d_snapshot(c->store);
    v->sequence=c->sequence;
    v->requested=s.requested;
    v->admitted=s.admitted;
    v->read_errors=s.read_errors;
    v->ready=ready_mask(c);
    v->pending_bit=c->pending_bit;
    v->dirty=c->dirty;
    v->warning_mask=c->warning_mask;
    v->quarantined=c->state==FAULT;
    v->last_store=c->last_store;
    v->last_refresh=c->last_refresh;
    for (unsigned i=0;i<FMI_ROW_COUNT;i++) {
        unsigned id=feature_ids[i];
        v->items[id]=c->objects[i].p;
        if (c->state==ATTACHED) v->proxies[id]=(struct fm_bool *)&c->rows[i].proxy;
    }
    return FMI_OK;
}
int iq4n_ready(struct iq4n *c,unsigned mask) {
    int rc=ui_status(c);
    if (rc) return rc;
    if (mask&~c->configurable || (mask&1u)) return FMI_INVALID;
    if (ready_mask(c)==mask) return FMI_OK;
    rc=iq4d_ready(c->store,mask);
    if (!rc) c->dirty|=IQ4N_CAMERA;
    return rc;
}
int iq4n_observe_ncm(struct iq4n *c,unsigned observation) {
    int rc=ui_status(c);
    if (rc) return rc;
    if (observation>2) return FMI_INVALID;
    /* 0 unknown, 1 NCM, 2 stock. No IO and no camera cache overwrite. */
    if (c->ncm_state!=observation) c->dirty|=IQ4N_NETWORK;
    c->ncm_state=observation;
    return FMI_OK;
}
int iq4n_language(struct iq4n *c,int chinese) {
    int rc=ui_status(c);
    if (rc) return rc;
    if (iq4n_locale_set_chinese(chinese)) return FMI_INVALID;
    c->dirty|=IQ4N_CAMERA|IQ4N_NETWORK;
    return FMI_OK;
}
int iq4n_drain(struct iq4n *c) {
    return c?iq4d_drain(c->store):FMI_INVALID;
}
int iq4n_pump(struct iq4n *c,struct iq4n_result *out) {
    if (!out) return FMI_INVALID;
    *out=(struct iq4n_result){0};
    int rc=ui_status(c);
    if (rc) return rc;
    struct iq4n_result result={0};
    if (c->pending_bit) {
        int stored=0;
        rc=iq4d_result(c->store,&stored);
        if (rc) return rc;
        unsigned bit=c->pending_bit;
        unsigned after=iq4d_snapshot(c->store).requested;
        result=(struct iq4n_result){c->sequence,bit,c->before,after,0,stored,0};
        c->last_store=stored;
        for (unsigned i=0;i<FMI_ROW_COUNT;i++)
            if (bit==FP_BIT(c->rows[i].id)) c->rows[i].error=stored;
        if (!stored && ((after^c->before)&bit)) {
            unsigned warning=bit==IQ4D_NR ? fp_file_backend_warning(&c->store->nr) :
                (unsigned)iq4_settings_snapshot(c->store->settings).durability_warning;
            c->warning_mask=(c->warning_mask&~bit)|(warning?bit:0);
        }
        c->dirty|=group(bit);
        c->pending_bit=0;
    }
    if (!c->dirty) return FMI_ALREADY;
    c->notifying=1;
    for (unsigned i=0;i<2;i++) {
        unsigned g=1u<<i;
        if (!(c->dirty&g)) continue;
        rc=notify_parent(c,c->parents[i]);
        if (rc) break;
        c->dirty&=~g;
        result.notified|=g;
    }
    c->notifying=0;
    c->last_refresh=result.notify_result=rc;
    *out=result;
    return rc;
}
int iq4n_detach(struct iq4n *c,const void *nav) {
    int rc=ui_status(c);
    if (rc) return rc;
    if (c->pending_bit || c->dirty) return FMI_BUSY;
    c->notifying=1;
    rc=detach_inner(c,nav);
    if (c->state==FAULT || c->state==DETACHED) (void)iq4d_ready(c->store,0);
    c->notifying=0;
    return rc;
}
int iq4n_close(struct iq4n **ptr) {
    if (!ptr || !*ptr) return FMI_INVALID;
    struct iq4n *c=*ptr;
    if (!same_owner(c)) return FMI_OWNER;
    if (c->state==FAULT) return FMI_FAULT;
    if (c->notifying || c->pending_bit || (c->state!=NEW && c->state!=DETACHED)) return FMI_BUSY;
    if (active==c) active=NULL;
    iq4d_close(c->store);
    free(c);
    *ptr=NULL;
    return FMI_OK;
}
#ifdef IQ4_SETTINGS_TESTING
int iq4n_fail_once(struct iq4n *c,unsigned bit,unsigned stage) {
    int rc=ui_status(c);
    if (rc) return rc;
    if (c->pending_bit || !(bit&IQ4N_ALL) || (bit&(bit-1))) return FMI_INVALID;
    if (bit==IQ4D_NR) fp_file_backend_fail_once(&c->store->nr,stage);
    else iq4_settings_test_fail_store(c->store->settings,stage);
    return FMI_OK;
}
#endif
