#include "bool_proxy.h"
_Static_assert(sizeof(void*)==8,"Native App uses LP64");
_Static_assert(offsetof(struct fm_vtable,get)==0x40,"Native Get slot");
_Static_assert(offsetof(struct fm_vtable,set)==0x48,"Native Set slot");
static const struct fm_vtable table={{0},fm_native_get,fm_native_set};
int fm_init(struct fm_bool *b,void *context,unsigned id,fm_get get,fm_set set) {
 if(!b || !get || !set)return -1;
 *b=(struct fm_bool){&table,context,get,set,id,0,0};return 0;
}
int fm_native_get(struct fm_bool *b) {
 if(!b || !b->get)return 0;
 int value=0;int rc=b->get(b->context,b->id,&value);
 if(!rc && value!=0 && value!=1)rc=-1;
 b->last_status=rc;return rc?0:value;
}
void fm_native_set(struct fm_bool *b,int desired) {
 if(!b || !b->set)return;
 if(desired!=0 && desired!=1){b->last_status=-1;return;}
 b->last_status=b->set(b->context,b->id,desired);
}
int fm_bind_available(struct fm_bool *b,fm_available available) {
 if(!b || !available)return -1;b->available=available;return 0;
}
