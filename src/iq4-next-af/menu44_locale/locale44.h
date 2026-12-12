#ifndef IQ44_LOCALE_H
#define IQ44_LOCALE_H
#include "module.h"
/* One UI owner. Confirm quiescence outside the frame, callbacks and key turns.
 * Face 1 requires the caller to have verified Noto Sans CJK SC coverage. */
#define IQ44_LOCALE 0x534d0207u
enum { IQ44_DEFAULT=0, IQ44_EN=1, IQ44_ZH=2, IQ44_CJK_SC=1 };
struct iq44_locale {
 uint32_t abi,bytes;
 uint64_t attachment,sequence;
 uint32_t language,face,safe,reserved;
};
_Static_assert(sizeof(struct iq44_locale)==40,"locale ABI");
struct iq44_state { uint64_t sequence;uint32_t language,face; };
static inline unsigned iq44_profile(const struct iq44_state *s){
 return !s->sequence?IQ44_DEFAULT:
    (s->language==IQ44_ZH && s->face==IQ44_CJK_SC?IQ44_ZH:IQ44_EN);
}
#endif
