struct fixture {
    uintptr_t owner;
    unsigned allocated,freed,in_callback,notify_fail,notifies,allow_network_event;
    uint32_t notified_requested;
    struct iq4_settings *settings;
    void *expected_event;
    unsigned char root[0x118],camera[0x118],network[0x118],nodes[2][0x20];
};
static uintptr_t table[24],bool_table[20];
static uintptr_t getword(const void *p,size_t off) {uintptr_t n;memcpy(&n,(const char *)p+off,sizeof n);return n;}
static void putword(void *p,size_t off,uintptr_t n) {memcpy((char *)p+off,&n,sizeof n);}
static void put32(void *p,size_t off,unsigned n) {memcpy((char *)p+off,&n,sizeof n);}
static void empty(void *p,unsigned label) {
    putword(p,0,(uintptr_t)table+16);put32(p,0x14,label);
    putword(p,0x30,(uintptr_t)p+0x28);putword(p,0x38,(uintptr_t)p+0x28);
}
static int owner(void *v,uintptr_t *out) {*out=((struct fixture *)v)->owner;return 0;}
static int allocate(void *v,size_t n,void **out) {
    *out=calloc(1,n);if(!*out)return -1;((struct fixture *)v)->allocated++;return 0;
}
static int release(void *v,void *p,size_t n) {(void)n;free(p);((struct fixture *)v)->freed++;return 0;}
static int bool_ctor(void *v,void *p,unsigned id,void *proxy,void *loader) {
    (void)v;(void)loader;put32(p,0x14,id);putword(p,0x20,(uintptr_t)proxy);return 0;
}
static int node_ctor(void *v,void *p,void *item) {
    (void)v;putword(p,8,(uintptr_t)p);putword(p,16,(uintptr_t)p);putword(p,24,(uintptr_t)item);return 0;
}
static int append(void *v,void *list,void *node) {
    (void)v;void *sentinel=(char *)list+16;void *last=(void *)getword(sentinel,16);
    putword(node,8,(uintptr_t)sentinel);putword(node,16,(uintptr_t)last);
    putword(last,8,(uintptr_t)node);putword(sentinel,16,(uintptr_t)node);return 0;
}
static int delete_bool(void *v,void *p) {return release(v,p,0);}
static int delete_node(void *v,void *p) {
    void *next=(void *)getword(p,8),*previous=(void *)getword(p,16);
    putword(previous,8,(uintptr_t)next);putword(next,16,(uintptr_t)previous);
    return release(v,p,0);
}
static int notify(void *v,void *event) {
    struct fixture *f=v;
    if(!f->in_callback)return 0;
    assert((event==f->expected_event || (f->allow_network_event && event==f->network+0x60)) && f->settings);
    f->notifies++;f->notified_requested=iq4_settings_snapshot(f->settings).requested;
    return f->notify_fail?-1:0;
}
static struct fmi_native native_api(struct fixture *f) {
    memset(f,0,sizeof *f);f->owner=1;
    empty(f->root,0x169);empty(f->camera,FMI_CAMERA_LABEL);empty(f->network,FMI_NETWORK_LABEL);
    node_ctor(f,f->nodes[0],f->camera);append(f,f->root+0x18,f->nodes[0]);
    node_ctor(f,f->nodes[1],f->network);append(f,f->root+0x18,f->nodes[1]);
    return (struct fmi_native){.context=f,.original_submenu_vptr=(uintptr_t)table+16,
        .submenu_vtable_with_RTTI16=table,.bool_vtable_with_RTTI16=bool_table,
        .current_owner=owner,.allocate=allocate,.release_unconstructed=release,
        .bool_ctor=bool_ctor,.node_ctor=node_ctor,.append_node=append,
        .delete_bool=delete_bool,.delete_node=delete_node,.notify=notify};
}
