#include "fit.h"
struct extent50 { uint16_t width, top, end, parity; };
#include "metrics50.inc"

int fit50(const struct row50 *r, struct pick50 *out) {
    if (!out) return FIT50_INVALID;
    *out = (struct pick50){0};
    if (!r || (r->wanted != FIT50_EN && r->wanted != FIT50_ZH) ||
        (r->smaller & ~7u) || !r->width || r->width > 65535 ||
        r->height < 64 || r->height > 65535 ||
        r->icon_y > r->height - 64 || !r->icon_x || r->icon_x > 65535)
        return FIT50_INVALID;
    static const uint8_t sizes[] = {32,36,48,64};
    int start=3;
    while (start >= 0 && sizes[start] != r->px) --start;
    if (start < 0) return FIT50_INVALID;
    unsigned face;
    for (face=0; face<2; ++face) {
        unsigned k=0;
        while (k<32 && r->face_sha[k]==sha50[face][k]) ++k;
        if (k==32) break;
    }
    if (face==2) return FIT50_UNSAFE;
    unsigned width=r->width < r->icon_x ? r->width : r->icon_x;
    for (int i=start; i>=0; --i) {
        if (i!=start && !(r->smaller & (1u<<i))) continue;
        unsigned profile=(r->wanted==FIT50_ZH && coverage50[face][i]) ? FIT50_ZH : FIT50_EN;
        const struct extent50 *p=&bounds50[face][profile-1][i];
        /* Difference of centered baselines vs 86px reference box. */
        int shift=((int)r->height + p->parity)/2 - 43;
        if (!p->width || p->width>width || p->top+shift<0 || p->end+shift>(int)r->height)
            continue;
        *out=(struct pick50){sizes[i],profile,coverage50[face][i]};
        return i==start ? FIT50_KEEP : FIT50_CHANGE_REQUIRED;
    }
    return FIT50_UNSAFE;
}
