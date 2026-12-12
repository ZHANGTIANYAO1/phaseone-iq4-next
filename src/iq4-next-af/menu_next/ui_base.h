#ifndef IQ4_SHOOTING_FEATURE_MENU_INTEGRATION_NATIVE_PARENT_H
#define IQ4_SHOOTING_FEATURE_MENU_INTEGRATION_NATIVE_PARENT_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { FMI_CAMERA_LABEL=0x294, FMI_NETWORK_LABEL=0x177,
 FMI_BOOL_VTABLE_ENTRIES=18, FMI_ROW_COUNT=5 };
enum { FMI_OK=0,FMI_ALREADY=1,FMI_INVALID=-80,FMI_OWNER=-81,FMI_PARENT=-82,
 FMI_BUSY=-83,FMI_NATIVE=-84,FMI_NOMEM=-85,FMI_FAULT=-86 };
/* All native callbacks are GUARDED boundaries returning0 after success.
 * Original C++ exceptions must be caught inside the callback, never cross C.
 * This portable component requires caller-provided callbacks.
 */
struct fmi_native {
 void *context;
 uintptr_t original_submenu_vptr;
 const void *submenu_vtable_with_RTTI16,*bool_vtable_with_RTTI16;
 int (*current_owner)(void *,uintptr_t *owner);
 int (*allocate)(void *,size_t,void **out);
 int (*release_unconstructed)(void *,void *,size_t);
 int (*submenu_ctor)(void *,void *,unsigned,void *,void *);
 int (*bool_ctor)(void *,void *,unsigned,void *,void *);
 int (*node_ctor)(void *,void *,void *);
 int (*append_node)(void *,void *list,void *node);
 int (*forwarder_ctor)(void *,void *,void *child_event,void *parent_event);
 int (*delete_submenu)(void *,void *);
 int (*delete_bool)(void *,void *);
 int (*delete_node)(void *,void *);
 int (*delete_forwarder)(void *,void *);
 int (*notify)(void *,void *event);
};

#ifdef __cplusplus
}
#endif
#endif
