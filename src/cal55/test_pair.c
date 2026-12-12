#include "pair.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#if defined(__aarch64__) && defined(__ARM_NEON) && !defined(P55_SCALAR)
#define VECTOR 1
#else
#define VECTOR 0
#endif
#ifdef NDEBUG
#error Assertions required
#endif
int main(void){
    int cases=0,rejected=0;
    uint16_t clip[4]={200,4096,65532,65535};
    for(unsigned k=0;k<130;k++){
        unsigned w=k==128?65536:4+k%37,h=k==129?65536:4+k%23;
        unsigned x=w==65536?0:k%3,y=h==65536?0:k%5;
        size_t stride=w+x+5,n=(h+y-1)*stride+w+x;
        uint16_t *a=malloc(n*2),*b=calloc(n,2);
        int32_t *work=malloc(8*w);
        phase55 out[4],saved[4];
        assert(a && b && work);
        memset(a,255,2*n);
#define RUN(NA,B,NB,W,H,X,Y,LIM,NEON,P,N,Q,M) pair55(a,NA,B,NB,stride,x+w,y+h,X,Y,W,H,LIM,NEON,P,N,Q,M)
        for(unsigned mode=0;mode<=VECTOR;mode++){
            assert(RUN(n,b,n,w,h,x,y,clip,mode,work,2*w,out,4)==0);
            for(int i=0;i<4;i++){
                int64_t pixels=out[i].rows*out[i].cols;
                assert(out[i].a==65535*pixels && out[i].b==0 && out[i].square==65535LL*65535*pixels);
                assert(out[i].total.lo==0 && out[i].total.hi==0 && out[i].clip_a==pixels && out[i].clip_b==pixels);
            }
            cases++;
        }
        memcpy(saved,out,sizeof(out));
        memset(work,0,8*w);
#define BAD(...) do {assert(RUN(__VA_ARGS__)==-1);rejected++;} while(0)
        BAD(n-1,b,n,w,h,x,y,clip,VECTOR,work,2*w,out,4);
        BAD(n,b,n-1,w,h,x,y,clip,VECTOR,work,2*w,out,4);
        BAD(n,a,n,w,h,x,y,clip,VECTOR,work,2*w,out,4);
        BAD(n,b,n,w,h,x,y,clip,VECTOR,work,2*w-1,out,4);
        BAD(n,b,n,w,h,x,y,clip,VECTOR,work,2*w,out,3);
        BAD(n,b,n,w,h,x,y,clip,VECTOR,work,2*w,(phase55*)work,4);
        BAD(n,b,n,w,h,x,y,clip,VECTOR,(int32_t*)a,2*w,out,4);
        BAD(n,b,n,w,h,x,y,clip,VECTOR,work,SIZE_MAX,out,4);
        BAD(n,b,n,w,h,x,y,clip,VECTOR,work,2*w,out,SIZE_MAX);
        BAD(n,b,n,w,h,UINT32_MAX,y,clip,VECTOR,work,2*w,out,4);
        BAD(n,b,n,w,h,x,UINT32_MAX,clip,VECTOR,work,2*w,out,4);
        BAD(n,b,n,w,h,x,y,NULL,VECTOR,work,2*w,out,4);
        BAD(n,b,n,w,h,x,y,clip,2,work,2*w,out,4);
        clip[3]=1;
        BAD(n,b,n,w,h,x,y,clip,VECTOR,work,2*w,out,4);
        clip[3]=65535;
        assert(!memcmp(saved,out,sizeof(out)));
        for(unsigned i=0;i<2*w;i++)assert(!work[i]);
        free(a);free(b);free(work);
    }
    printf("cases=%d rejected=%d neon=%d\n",cases,rejected,VECTOR);
}
