#include "single.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef NDEBUG
#error Assertions required
#endif

enum { W=33, H=27, PITCH=39 };
typedef struct {
    uint16_t data[H*PITCH];
    unsigned band, fault, calls;
    stats57 *out;
} sample;

static int provide(void *ctx, uint32_t row, uint32_t width, uint32_t rem, band57 *b) {
    sample *s = ctx;
    unsigned n = s->band ? s->band : 1+row%5;
    if (n > rem) n = rem;
    *b = (band57){s->data + row*PITCH,(n-1)*PITCH+width,PITCH,row,n};
    ++s->calls;
    if (n == rem) {
        switch (s->fault) {
        case 1: return 1;
        case 2: b->samples--; break;
        case 3: b->stride = width-1; break;
        case 4: b->first_row++; break;
        case 5: b->pixels = NULL; break;
        case 6: b->rows = 0; break;
        case 7: b->rows++; break;
        case 8: b->samples = SIZE_MAX; break;
        case 9: b->pixels = (void *)s->out; break;
        }
    }
    return 0;
}

static int compare(const void *a, const void *b) {
    return (int)*(const uint16_t *)a - (int)*(const uint16_t *)b;
}
static uint64_t ranked(const uint16_t *v, unsigned n, uint64_t numerator) {
    if (!n) return UINT64_MAX;
    return v[(n*numerator-1)/100000];
}
static stats57 reference(const sample *s, unsigned k, unsigned x, unsigned y,
                         unsigned w, unsigned h, unsigned black, unsigned white) {
    uint16_t list[W*H];
    unsigned n = 0;
    stats57 t = {0};
    unsigned low = black+(white-black)/100, high = white-(white-black)/100;
    for (unsigned r=0; r<H; ++r) {
        for (unsigned c=0; c<W; ++c) {
            int active = r>=y && r<y+h && c>=x && c<x+w;
            if ((active ? 0u : 4u) + 2*(r%2) + c%2 != k) continue;
            unsigned v = s->data[r*PITCH+c];
            list[n++] = (uint16_t)v;
            t.n++;
            t.sum += v;
            t.zero += v==0;
            t.below_black += v<black;
            t.equal_black += v==black;
            t.below_or_equal_one += v<=low;
            t.exact_low_boundary += v==low;
            t.above_or_equal_99 += v>=high;
            t.at_or_above_white += v>=white;
            t.exactly_white += v==white;
            t.above_white += v>white;
            t.full_code += v==65535;
            t.white_as_span += v<=black+white/100;
            t.no_black += v<=white/100;
        }
    }
    qsort(list,n,sizeof *list,compare);
    t.minimum = n ? list[0] : UINT64_MAX;
    t.p001 = ranked(list,n,100);
    t.p01 = ranked(list,n,1000);
    t.median = ranked(list,n,50000);
    t.p99 = ranked(list,n,99000);
    t.p99999 = ranked(list,n,99999);
    t.maximum = n ? list[n-1] : UINT64_MAX;
    return t;
}
static int stripe(void *ctx, uint32_t row, uint32_t width, uint32_t rem, band57 *b) {
    uint16_t *p=ctx;
    unsigned n=rem<31?rem:31;
    for (unsigned j=0; j<n; ++j)
        for (unsigned i=0; i<width; ++i)
            p[j*width+i]=(uint16_t)((((row+j)/2)*(width/2)+i/2)/3);
    *b=(band57){p,n*width,width,row,n};
    return 0;
}
static void wide(void) {
    enum { SIDE=800, N=SIDE*SIDE/4 };
    uint16_t *buf=malloc(31*SIDE*sizeof *buf), *sorted=malloc(N*sizeof *sorted);
    assert(buf && sorted);
    for (unsigned i=0; i<N; ++i) sorted[i]=(uint16_t)(i/3);
    qsort(sorted,N,sizeof *sorted,compare);
    stats57 out[8];
    assert(!single57(stripe,buf,SIDE,SIDE,0,0,SIDE,SIDE,10,60010,out,8));
    for (unsigned k=0;k<4;k++) {
        assert(out[k].n==N && out[k].p001==ranked(sorted,N,100));
        assert(out[k].p01==ranked(sorted,N,1000) && out[k].median==ranked(sorted,N,50000));
        assert(out[k].p99==ranked(sorted,N,99000) && out[k].p99999==ranked(sorted,N,99999));
        assert(out[k].p99999<out[k].maximum);
        assert(out[k+4].n==0 && out[k+4].maximum==UINT64_MAX);
    }
    free(buf);
    free(sorted);
}
int main(void) {
    wide();
    sample s = {0};
    stats57 out[8], saved[8];
    s.out = out;
    unsigned ok = 1, rejected = 0;
    const unsigned bounds[][2] = {{1,101},{200,10200},{227,11637},{65325,65535}};
    const unsigned boxes[][4] = {{0,0,W,H},{0,1,32,24},{1,0,31,27},{3,5,25,17},{29,23,4,4}};
    const unsigned bands[] = {0,1,2,7,32};
    for (unsigned i=0; i<4; ++i) {
        unsigned b=bounds[i][0], t=bounds[i][1], lo=b+(t-b)/100, hi=t-(t-b)/100;
        unsigned v[] = {0,b-1,b,b+1,lo-1,lo,lo+1,hi-1,hi,hi+1,t-1,t,t<65535?t+1:t,65535};
        for (unsigned j=0; j<H*PITCH; ++j) s.data[j]=(uint16_t)v[(j*5+j/PITCH)%14];
        uint16_t copy[H*PITCH];
        memcpy(copy,s.data,sizeof copy);
        for (unsigned k=0; k<5; ++k) {
            const unsigned *p=boxes[k];
            for (unsigned j=0; j<5; ++j) {
                s.band=bands[j];
                assert(!single57(provide,&s,W,H,p[0],p[1],p[2],p[3],b,t,out,8));
                for (unsigned phase=0; phase<8; ++phase) {
                    stats57 ref=reference(&s,phase,p[0],p[1],p[2],p[3],b,t);
                    assert(!memcmp(&out[phase],&ref,sizeof ref));
                }
                assert(!memcmp(copy,s.data,sizeof copy));
                ++ok;
            }
        }
    }
    memset(out,37,sizeof out);
    memcpy(saved,out,sizeof out);
    s.band=4;
    for (s.fault=1; s.fault<=9; ++s.fault) {
        s.calls=0;
        int rc=single57(provide,&s,W,H,0,0,W,H,7,207,out,8);
        assert(rc==(s.fault==1?S57_READ:S57_BAND) && s.calls==7);
        assert(!memcmp(out,saved,sizeof out));
        ++rejected;
    }
    s.calls=0;
#define BAD(...) do { assert(single57(__VA_ARGS__)==S57_INPUT); \
    assert(!s.calls && !memcmp(saved,out,sizeof out)); ++rejected; } while (0)
    BAD(NULL,&s,W,H,0,0,W,H,7,207,out,8);
    BAD(provide,&s,W,H,0,0,W,H,7,207,NULL,8);
    BAD(provide,&s,W,H,0,0,W,H,7,207,out,7);
    BAD(provide,&s,W,H,0,0,W,H,7,207,out,SIZE_MAX);
    BAD(provide,&s,W,H,0,0,W,H,0,207,out,8);
    BAD(provide,&s,W,H,0,0,W,H,7,106,out,8);
    BAD(provide,&s,W,H,0,0,W,H,7,65536,out,8);
    BAD(provide,&s,W,H,0,0,W,3,7,207,out,8);
    BAD(provide,&s,W,H,1,0,W,H,7,207,out,8);
    BAD(provide,&s,W,H,0,UINT32_MAX,W,H,7,207,out,8);
    BAD(provide,&s,65537,H,0,0,W,H,7,207,out,8);
    printf("checked=%u rejected=%u\n",ok,rejected);
}
