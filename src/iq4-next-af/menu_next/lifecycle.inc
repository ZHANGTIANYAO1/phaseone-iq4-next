static int find_parents(struct iq4n *context,void *root,void **parents) {
 if(!root || word(root,0)!=context->api.original_submenu_vptr || u32(root,0x14)!=0x169)
  return FMI_PARENT;
 uintptr_t sentinel=(uintptr_t)root+0x28,previous=sentinel,node=word(root,0x30);
 unsigned count=0;
 while(node!=sentinel) {
  if(!node || ++count>256 || word((void*)node,0x10)!=previous)return FMI_PARENT;
  void *item=(void*)word((void*)node,0x18);
  if(!item)return FMI_PARENT;
  if(word(item,0)==context->api.original_submenu_vptr) {
   unsigned label=u32(item,0x14);
   if(label==FMI_CAMERA_LABEL || label==FMI_NETWORK_LABEL) {
    unsigned index=label==FMI_NETWORK_LABEL;
    if(parents[index])return FMI_PARENT;
    parents[index]=item;
   }
  }
  previous=node;
  node=word((void*)node,8);
 }
 return word((void*)sentinel,0x10)==previous && parents[0] && parents[1]?FMI_OK:FMI_PARENT;
}
static int delete_object(struct iq4n *c,unsigned i) {
 struct owned *o=&c->objects[i];if(!o->p)return 0;int rc;
 if(!o->constructed)rc=c->api.release_unconstructed(c->api.context,o->p,o->bytes);
 else if(i<FIRST_NODE)rc=c->api.delete_bool(c->api.context,o->p);
 else rc=c->api.delete_node(c->api.context,o->p);
 if(rc){c->state=FAULT;return FMI_NATIVE;}*o=(struct owned){0};return 0;
}
static int row_is_linked(const struct iq4n *context,unsigned index) {
 const void *parent=parent_for_id(context,feature_ids[index]);
 uintptr_t sentinel=(uintptr_t)parent+0x28;
 uintptr_t node=(uintptr_t)context->objects[FIRST_NODE+index].p;
 unsigned count=0;
 for(uintptr_t cursor=word(parent,0x30);cursor!=sentinel;cursor=word((void*)cursor,8)) {
  if(!cursor || ++count>256)return 0;
  if(cursor==node)return word((void*)cursor,0x18)==(uintptr_t)context->objects[index].p;
 }
 return 0;
}
static int cleanup(struct iq4n *context) {
 for(unsigned i=FIRST_NODE;i<OBJECT_COUNT;i++)if(delete_object(context,i))return FMI_NATIVE;
 for(unsigned i=0;i<FIRST_NODE;i++)if(delete_object(context,i))return FMI_NATIVE;
 return FMI_OK;
}
static int attach_inner(struct iq4n *context,void *root,void *loader) {
 if(!context || !loader)return FMI_INVALID;
 uintptr_t thread=0;
 if(context->api.current_owner(context->api.context,&thread) || !thread)return FMI_OWNER;
 if(context->state==FAULT)return FMI_FAULT;
 if(context->state==ATTACHED && context->owner_thread!=thread)return FMI_OWNER;
 if(context->state!=ATTACHED && (context->state!=NEW || (active && active!=context)))
  return FMI_BUSY;
 void *parents[2]={0};
 int result=find_parents(context,root,parents);
 if(result)return result;
 if(context->state==ATTACHED) {
  if(context->root!=root || parents[0]!=context->parents[0] ||
     parents[1]!=context->parents[1] || context->loader!=loader)return FMI_BUSY;
  for(unsigned i=0;i<FMI_ROW_COUNT;i++)if(!row_is_linked(context,i))return FMI_BUSY;
  return FMI_ALREADY;
 }
 context->owner_thread=thread;
 context->root=root;
 context->parents[0]=parents[0];
 context->parents[1]=parents[1];
 context->loader=loader;
 context->state=ATTACHING;
 active=context;
 for(unsigned i=0;i<OBJECT_COUNT;i++) {
  struct owned *object=&context->objects[i];
  object->bytes=i<FIRST_NODE?0x28:0x20;
  if(context->api.allocate(context->api.context,object->bytes,&object->p) || !object->p) {
   result=FMI_NOMEM;
   goto failed;
  }
 }
 for(unsigned i=0;i<FMI_ROW_COUNT;i++) {
  struct owned *row=&context->objects[i],*node=&context->objects[FIRST_NODE+i];
  if(context->api.bool_ctor(context->api.context,row->p,0xffffffffu,&context->rows[i].proxy,loader)) {
   result=FMI_NATIVE;
   goto failed;
  }
  row->constructed=1;
  putword(row->p,0,(uintptr_t)context->bool_vtable+16);
  if(context->api.node_ctor(context->api.context,node->p,row->p)) {
   result=FMI_NATIVE;
   goto failed;
  }
  node->constructed=1;
 }
 for(unsigned i=0;i<FMI_ROW_COUNT;i++) {
  struct owned *node=&context->objects[FIRST_NODE+i];
  unsigned char *parent=parent_for_id(context,feature_ids[i]);
  if(context->api.append_node(context->api.context,parent+0x18,node->p)) {
   result=FMI_NATIVE;
   goto failed;
  }
  node->linked=1;
 }
 context->state=ATTACHED;
 context->ever_published=1;
 if(notify_parent(context,parents[0]) || notify_parent(context,parents[1]))return FMI_NATIVE;
 return FMI_OK;
failed:
 if(cleanup(context))return FMI_NATIVE;
 context->state=NEW;
 context->owner_thread=0;
 active=NULL;
 return result;
}
static int private_item(const struct iq4n *c,uintptr_t p) {
 if(!p)return 0;if((uintptr_t)c->parents[0]==p || (uintptr_t)c->parents[1]==p)return 1;
 for(unsigned i=0;i<FMI_ROW_COUNT;i++)if((uintptr_t)c->objects[i].p==p)return 1;return 0;
}
static int detach_inner(struct iq4n *c,const void *nav) {
 if(!c || !nav)return FMI_INVALID;if(!owner_ok(c))return FMI_OWNER;
 if(c->state==FAULT)return FMI_FAULT;if(c->state!=ATTACHED)return FMI_BUSY;
 unsigned depth=u32(nav,0x348);if(depth>7)return FMI_BUSY;
 for(unsigned i=0;i<=depth;i++)if(private_item(c,word(nav,0x308+i*8)))return FMI_BUSY;
 if(private_item(c,word(nav,0x350)))return FMI_BUSY;
 c->state=ATTACHING;
 if(cleanup(c))return FMI_NATIVE;c->state=DETACHED;
 if(notify_parent(c,c->parents[0]) || notify_parent(c,c->parents[1]))return FMI_NATIVE;
 return FMI_OK;
}
