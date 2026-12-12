#include "highlight.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"failed at %d\n",__LINE__); exit(1); } } while (0)
#if defined(__aarch64__) && defined(__ARM_NEON) && !defined(H54_SCALAR)
#define VECTOR 1
#else
#define VECTOR 0
#endif
enum { STRIDE=47, WIDTH=42, HEIGHT=17 };
static uint16_t src[STRIDE*HEIGHT];
static unsigned max2(unsigned a,unsigned b){return a>b?a:b;}
static unsigned min2(unsigned a,unsigned b){return a<b?a:b;}

/* Direct indexing, without a row cache. Synthetic black=100, white=1100. */
static void reference(int x,int y,int w,int h,h54_result *out){
    for(int j=y;j<y+h;j++)for(int i=x;i<x+w;i++){
        h54_result *r=out+2*(j&1)+(i&1);
        const uint16_t *p=src+j*STRIDE+i;
        unsigned v=*p,best=0;
        for(int dy=-2;dy<=2;dy+=2)for(int dx=-2;dx<=2;dx+=2){
            if((!dx&&!dy)||i+dx<x||j+dy<y||i+dx>=x+w||j+dy>=y+h)continue;
            best=max2(best,p[dy*STRIDE+dx]);
        }
        r->n++;
        r->below_black+=v<100;
        r->equal_black+=v==100;
        r->below_or_equal_one+=v<=110;
        r->exact_low_boundary+=v==110;
        r->above_or_equal_99+=v>=1090;
        r->at_or_above_white+=v>=1100;
        r->exactly_white+=v==1100;
        r->above_white+=v>1100;
        r->full_code+=v==65535;
        r->isolated99+=v>=1090&&best<1090;
        r->supported99+=v>=1090&&best>=1090;
        r->high_with_half_neighbor+=v>=1090&&best>=600;
        r->white_with_white_neighbor+=v>=1100&&best>=1100;
        r->maximum=max2((unsigned)r->maximum,v);
        r->adjacent_pair_peak=max2((unsigned)r->adjacent_pair_peak,min2(v,best));
        if(i+2<x+w&&j+2<y+h){
            unsigned least=min2(min2(v,p[2]),min2(p[2*STRIDE],p[2*STRIDE+2]));
            r->block_2x2_peak=max2((unsigned)r->block_2x2_peak,least);
        }
    }
}
int main(void){
    uint16_t scratch[3*(WIDTH+4)];
    const uint16_t levels[]={0,99,100,109,110,111,599,600,1089,1090,1099,1100,1101,65535};
    uint32_t state=123;
    unsigned cases=0;
    for(int i=0;i<STRIDE*HEIGHT;i++){
        state=state*1664525u+1013904223u;
        src[i]=levels[(state>>16)%14];
    }
    for(int y=0;y<2;y++)for(int x=0;x<2;x++)
    for(int w=4;w<=WIDTH-x;w++)for(int h=4;h<=HEIGHT-y;h++){
        h54_result expected[4]={{0}},actual[4];
        reference(x,y,w,h,expected);
        size_t n=h54_words(w);
        CHECK(n==3u*(w+4u));
        for(unsigned mode=0;mode<=1;mode++){
            memset(actual,0,sizeof actual);
            int rc=h54_scan(src,STRIDE*HEIGHT,STRIDE,WIDTH,HEIGHT,x,y,w,h,100,1100,
                            mode,scratch,n,actual,4);
            if(mode&&!VECTOR){CHECK(rc==-1);continue;}
            CHECK(rc==0&&memcmp(expected,actual,sizeof actual)==0);
            CHECK(h54_scan(src,STRIDE*HEIGHT,STRIDE,WIDTH,HEIGHT,x,y,w,h,100,1100,
                           mode,scratch,n-1,actual,4)==-1);
            CHECK(memcmp(expected,actual,sizeof actual)==0);
        }
        ++cases;
    }
    printf("highlight cases=%u neon=%d\n",cases,VECTOR);
    return 0;
}
