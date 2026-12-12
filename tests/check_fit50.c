/* Always evaluate assertions in release builds. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include "fit.h"

static void check(struct row50 row, int rc, unsigned px, unsigned profile, unsigned qualified) {
    struct pick50 out = {99,99,99};
    assert(fit50(&row,&out)==rc);
    assert(out.px==px && out.profile==profile && out.qualified==qualified);
}

int main(void) {
    struct row50 r={FIT50_ZH,64,0,450,100,220,8,{0xb2}};
    check(r,FIT50_UNSAFE,0,0,0);
    r.smaller=FIT50_TO32 | FIT50_TO36 | FIT50_TO48;
    check(r,FIT50_CHANGE_REQUIRED,36,FIT50_ZH,1);
    r.icon_x--;
    check(r,FIT50_CHANGE_REQUIRED,32,FIT50_ZH,1);
    r.wanted=FIT50_EN;
    check(r,FIT50_CHANGE_REQUIRED,36,FIT50_EN,1);
    r.wanted=FIT50_ZH;
    r.icon_x=430;
    check(r,FIT50_KEEP,64,FIT50_ZH,1);
    r.width=320;
    check(r,FIT50_CHANGE_REQUIRED,48,FIT50_ZH,1);
    r.smaller=FIT50_TO32;
    check(r,FIT50_CHANGE_REQUIRED,32,FIT50_ZH,1);
    r.px=32;
    check(r,FIT50_KEEP,32,FIT50_ZH,1);
    r.face_sha[0]=0xa1;
    check(r,FIT50_KEEP,32,FIT50_EN,0);
    r.height=64;
    r.icon_y=0;
    check(r,FIT50_UNSAFE,0,0,0);
    r.height=66;
    check(r,FIT50_KEEP,32,FIT50_EN,0);
    r.face_sha[31]=1;
    check(r,FIT50_UNSAFE,0,0,0);
    r.icon_y=3;
    check(r,FIT50_INVALID,0,0,0);
    r.icon_y=0;
    r.px=41;
    check(r,FIT50_INVALID,0,0,0);
    assert(fit50(&r,NULL)==FIT50_INVALID);
    puts("synthetic fit50 passed");
    return 0;
}
