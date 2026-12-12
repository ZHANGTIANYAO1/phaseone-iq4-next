#include "eye_pick.h"
#include <math.h>
#include <stdio.h>

typedef struct {
    iq4_eye_quality a, b;
    int index;
    iq4_eye_pick_basis basis;
    iq4_eye_pick_reason reason;
} trial;

#define E(p,c) {p,c,1,1,1}
#define REJECT(reason) -1,IQ4_EYE_BASIS_NONE,reason
int main(void) {
    const trial cases[] = {
        {E(200,.1),E(100,.9),0,IQ4_EYE_BASIS_PIXELS,IQ4_EYE_ACCEPTED},
        {E(UINT64_MAX-1,.9),E(UINT64_MAX,.1),1,IQ4_EYE_BASIS_PIXELS,IQ4_EYE_ACCEPTED},
        {E(100,.2),E(100,.8),1,IQ4_EYE_BASIS_CONFIDENCE,IQ4_EYE_ACCEPTED},
        {{0,.6,0,1,1},E(80,.2),0,IQ4_EYE_BASIS_CONFIDENCE,IQ4_EYE_ACCEPTED},
        {E(0,.9),E(1,.1),1,IQ4_EYE_BASIS_ONLY_USABLE,IQ4_EYE_ACCEPTED},
        {E(7,.8),E(7,.8),REJECT(IQ4_EYE_AMBIGUOUS_EVIDENCE)},
        {E(5,.8),{5,0,1,0,1},REJECT(IQ4_EYE_INSUFFICIENT_EVIDENCE)},
        {E(0,1),E(0,.8),REJECT(IQ4_EYE_NO_USABLE)},
        {{0,0,0,1,1},E(0,1),REJECT(IQ4_EYE_NO_POSITIVE_USABLE_EVIDENCE)},
        {E(100,NAN),E(50,.6),REJECT(IQ4_EYE_INVALID_EVIDENCE)},
        {E(100,INFINITY),E(50,.6),REJECT(IQ4_EYE_INVALID_EVIDENCE)},
        {{2,.2,1,1,2},E(3,.6),REJECT(IQ4_EYE_INVALID_EVIDENCE)}
    };
    size_t n=sizeof cases/sizeof cases[0];
    for (size_t i=0;i<n;i++) for (int swap=0;swap<2;swap++) {
        const trial *t=&cases[i];
        iq4_eye_quality q[2];
        q[swap]=t->a; q[1-swap]=t->b;
        iq4_eye_pick_result r=iq4_eye_pick(q);
        int expected=t->index<0 ? -1 : (t->index^swap);
        if (r.selected!=expected || r.reason!=t->reason || r.basis!=t->basis) {
            fprintf(stderr,"case=%zu swap=%d selected=%d basis=%s reason=%s\n",i,swap,r.selected,
                    iq4_eye_pick_basis_name(r.basis),iq4_eye_pick_reason_name(r.reason));
            return 1;
        }
    }
    if (iq4_eye_pick(NULL).reason!=IQ4_EYE_INVALID_EVIDENCE) return 1;
    printf("synthetic eye selection: %zu checks including swaps and null input\n",2*n+1);
    return 0;
}
