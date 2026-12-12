#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include "eye51/filter51.h"

static void verify(const float *p,int expected) {
    assert(iq4af_scalar51(p,p+32)==expected);
    assert(iq4af_skip51(p,p+32)==expected);
    if (expected)
        for (unsigned j=0;j<32;++j)
            assert(p[j]*p[j+32]<.86f*.86f);
}

int main(void) {
    float p[64]={0};
    const float threshold=.86f*.86f;
    uint32_t below=iq4af_bits51(&threshold)-1;
    const uint32_t bad[]={0x80000000u,0xbf800000u,0x7f800000u,0xff800000u,
                          0x7fc00000u,0x7f800001u,0x3f800001u};
    verify(p,1);
    for (unsigned i=0;i<32;++i) {
        p[i]=1;
        memcpy(p+i+32,&below,4);
    }
    verify(p,1);
    for (unsigned i=0;i<64;++i) {
        const float saved=p[i];
        for (unsigned k=0;k<sizeof bad/sizeof *bad;++k) {
            memcpy(p+i,bad+k,4);
            verify(p,0);
        }
        if (i>=32) {
            p[i]=threshold;
            verify(p,0);
        }
        p[i]=saved;
    }
    uint32_t state=9;
    unsigned skips=0;
    for (unsigned i=0;i<100000;++i) {
        int expected=1;
        for (unsigned j=0;j<64;++j) {
            state=1664525u*state+1013904223u;
            p[j]=(state>>8)*(1.f/16777216.f);
            if (j>=32) {
                if (i&1) p[j]*=.72f;
                expected &= p[j]<threshold;
            }
        }
        verify(p,expected);
        skips+=(unsigned)expected;
    }
    assert(skips>=50000 && skips<100000);
    puts("synthetic filter51 passed");
    return 0;
}
