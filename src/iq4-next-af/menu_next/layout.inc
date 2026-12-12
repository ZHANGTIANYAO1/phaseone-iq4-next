enum { NEW=0,ATTACHING=1,ATTACHED=2,DETACHED=3,FAULT=4 };
enum { FIRST_NODE=FMI_ROW_COUNT, OBJECT_COUNT=2*FMI_ROW_COUNT };
struct owned {void *p;size_t bytes;unsigned constructed,linked;};
struct row {struct fm_bool proxy;struct iq4n *owner;unsigned id;int error;};
struct iq4n {
 struct fmi_native api;struct iq4d *store;
 uint64_t sequence;
 unsigned pending_bit,before,warning_mask,dirty,configurable,notifying,ncm_state;
 int last_store,last_refresh;
 struct row rows[FMI_ROW_COUNT];struct owned objects[OBJECT_COUNT];
 _Alignas(16) unsigned char bool_vtable[16+FMI_BOOL_VTABLE_ENTRIES*8];
 uintptr_t owner_thread;void *root,*parents[2],*loader;unsigned state,ever_published;
 size_t memory_bytes;
};
static struct iq4n *active;
static const unsigned feature_ids[FMI_ROW_COUNT]={FP_USB_NCM,FP_PREVIEW_STABILIZATION,FP_PHOTO_STABILIZATION,FP_CAPTURE_SOUNDS,IQ4N_NR_ID};
_Static_assert(FP_VISIBLE_COUNT+1==FMI_ROW_COUNT,"Only shooting-related rows are visible");
static uintptr_t word(const void *p,size_t off) {uintptr_t v;memcpy(&v,(const unsigned char*)p+off,sizeof(v));return v;}
static unsigned u32(const void *p,size_t off) {unsigned v;memcpy(&v,(const unsigned char*)p+off,sizeof(v));return v;}
static void putword(void *p,size_t off,uintptr_t v) {memcpy((unsigned char*)p+off,&v,sizeof(v));}
static int owner_ok(struct iq4n *c) {
 uintptr_t thread=0;return c && !c->api.current_owner(c->api.context,&thread) && thread && thread==c->owner_thread;
}
static int valid_api(const struct fmi_native *api) {
 return api && api->original_submenu_vptr && api->bool_vtable_with_RTTI16 &&
        api->current_owner && api->allocate && api->release_unconstructed &&
        api->bool_ctor && api->node_ctor && api->append_node &&
        api->delete_bool && api->delete_node && api->notify;
}
static void *parent_for_id(const struct iq4n *context,unsigned id) {
 return context->parents[id==FP_USB_NCM];
}
static struct row *by_item(void *item) {
 if(!active)return NULL;
 for(unsigned i=0;i<FMI_ROW_COUNT;i++) {
  if(active->objects[i].p==item)return &active->rows[i];
 }
 return NULL;
}
