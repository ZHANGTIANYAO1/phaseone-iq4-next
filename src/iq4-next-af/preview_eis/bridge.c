#include "bridge.h"
#include "../../iq4-liveview-eis/adapter.h"
#include <string.h>

static void release_input(void *p) { ++*(int *)p; }

/* Host-only immutable source. The callback counts releases, not vendor locks. */
int iq4_preview_rgb(const uint8_t *rgb, uint8_t *dst, int dx, int dy, size_t budget) {
    enum { W=1024, H=764, ROW=W*3, N=ROW*H, ONE=65536, SCALE=61440 };
    if (!rgb || !dst || dx < -31 || dx > 31 || dy < -23 || dy > 23) return -10;
    int32_t matrix[9]={SCALE,0,(W-1)*2048+dx*ONE,
                       0,SCALE,(H-1)*2048+dy*ONE,0,0,ONE};
    struct lve_locked_source lease={0};
    struct lve_frame *frame=NULL;
    struct lve_view view={0};
    int releases=0;
    int rc=lve_adopt_locked(&lease,rgb,N,W,H,ROW,1,release_input,&releases);
    if (rc) return rc;
    rc=lve_prepare(&lease,matrix,W,budget,NULL,&frame);
    int unlock=lve_unlock_source(&lease);
    if (rc) return rc;
    rc=lve_borrow(frame,&view);
    int owner=lve_release_owner(&frame);
    if (rc) return rc;
    if (unlock || releases!=1 || owner || view.payload_bytes!=N || view.stride!=ROW) rc=-11;
    if (!rc) memcpy(dst,view.pixels,N);
    int end=lve_release_view(&view);
    return rc ? rc : end;
}
