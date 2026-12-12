#define _POSIX_C_SOURCE 200809L
#include "stream.h"
#include "source.h"
#include "pair.h"
#include <stdlib.h>
#include <stdio.h>
#include <assert.h>
#if defined(__aarch64__) && defined(__ARM_NEON) && !defined(P56_SCALAR)
#define VECTOR56 1
#else
#define VECTOR56 0
#endif
#ifdef NDEBUG
#error Assertions required
#endif

#include <string.h>
#include <fcntl.h>
#include <unistd.h>
typedef struct {
    unsigned width,max_rows,mode,inject,at,seen;
    uint16_t *full[2],*buf[2];
} data56;
static unsigned ok,fail,file_tests;
static uint32_t seed=3367;
static uint32_t rand56(void){seed=seed*1664525u+1013904223u;return seed;}
static int feed(void *ctx,uint32_t x,uint32_t y,uint32_t w,uint32_t rem,strip56 pair[2]){
    data56 *d=ctx;
    unsigned h=d->mode?1+rand56()%d->max_rows:d->max_rows;
    if(h>rem)h=rem;
    for(unsigned k=0;k<2;k++){
        unsigned stride=w+(d->seen+k*3)%7;
        size_t need=(h-1)*stride+w;
        free(d->buf[k]);
        uint16_t *p=d->buf[k]=malloc(need*2);
        assert(p);
        for(unsigned j=0;j<h;j++)
            memcpy(p+j*stride,d->full[k]+(j+y)*d->width+x,w*2);
        pair[k]=(strip56){p,need,stride,x,y,w,h};
    }
    if(++d->seen==d->at){
        switch(d->inject){
        case 1:return 1;
        case 2:pair[0].samples--;break;
        case 3:pair[1].samples--;break;
        case 4:pair[1].pixels=pair[0].pixels;break;
        case 5:pair[1].stride=w-1;break;
        case 6:pair[0].x++;break;
        case 7:pair[1].y--;break;
        case 8:pair[0].w--;break;
        case 9:pair[0].h=pair[1].h=0;break;
        case 10:pair[1].h++;break;
        case 11:pair[0].h=pair[1].h=rem+1;break;
        case 12:pair[1].pixels=NULL;break;
        case 13:pair[1].samples=SIZE_MAX;break;
        case 14:pair[1].pixels=(void*)((uintptr_t)pair[1].pixels+1);break;
        case 15:pair[0].y++;pair[1].y++;break;
        case 16:return -2;
        }
    }
    return 0;
}
static void unchanged(const phase56 *p){
    unsigned char expected[608];
    memset(expected,93,sizeof expected);
    assert(!memcmp(p,expected,sizeof expected));fail++;
}
static void trial(unsigned x,unsigned y,unsigned w,unsigned h,unsigned pattern){
    unsigned width=w+x,height=h+y;
    size_t size=(size_t)width*height;
    data56 d={.width=width};
    int32_t *scratch=malloc(4*w*sizeof *scratch);
    assert(scratch);
    for(unsigned k=0;k<2;k++){
        d.full[k]=malloc(size*2);
        assert(d.full[k]);
        for(size_t j=0;j<size;j++){
            unsigned v=rand56()>>16;
            if(pattern==1)v=k?65535:0;
            if(pattern==2)v=((j/width/2+k)%2)*65535;
            if(pattern==3)v=k?1:65533-(j==(size_t)y*width+x);
            d.full[k][j]=(uint16_t)v;
        }
    }
    uint16_t clip[]={2,1234,65532,65535};
    phase55 ref[4];
    phase56 got[4];
    assert(!pair55(d.full[0],size,d.full[1],size,width,width,height,x,y,w,h,clip,0,scratch,2*w,ref,4));
    unsigned bands[]={1,2,3,5,7,16,h,h+3,9};
    for(unsigned k=0;k<sizeof bands/sizeof bands[0];k++){
        d.mode=k==8;
        d.max_rows=bands[k];
        for(unsigned backend=0;backend<=VECTOR56;backend++){
            d.seen=0;
            assert(!pair56(feed,&d,width,height,x,y,w,h,clip,backend,scratch,4*w,got,4));
            assert(!memcmp(ref,got,sizeof ref));ok++;
        }
    }
    if(w==37 && h==19){
        memset(got,93,sizeof got);
        d.mode=0;
        d.max_rows=3;
        for(unsigned when=1;when<=7;when++){
            for(unsigned fault=1;fault<=16;fault++){
                d.seen=0;d.at=when;d.inject=fault;
                int rc=pair56(feed,&d,width,height,x,y,w,h,clip,VECTOR56,scratch,4*w,got,4);
                assert(rc==(fault==1 || fault==16?P56_READ:P56_STRIP));
                assert(d.seen==when);
                unchanged(got);
            }
        }
        d.seen=0;
#define BAD(F,X,Y,W,H,C,M,S,N,R,L) do { \
    assert(pair56(F,&d,width,height,X,Y,W,H,C,M,S,N,R,L)==P56_INVALID); \
    assert(!d.seen);unchanged(got); }while(0)
        BAD(NULL,x,y,w,h,clip,VECTOR56,scratch,4*w,got,4);
        BAD(feed,x,y,w,h,clip,2,scratch,4*w,got,4);
        BAD(feed,x,y,w,h,clip,0,scratch,4*w-1,got,4);
        BAD(feed,x,y,w,h,clip,0,scratch,SIZE_MAX,got,4);
        BAD(feed,x,y,w,h,clip,VECTOR56,scratch,4*w,got,3);
        BAD(feed,x,y,w,h,clip,VECTOR56,scratch,4*w,got,SIZE_MAX);
        BAD(feed,x,y,w,h,clip,VECTOR56,scratch,4*w,(phase56*)scratch,4);
        BAD(feed,x,y,w,h,NULL,VECTOR56,scratch,4*w,got,4);
        BAD(feed,x,y,3,h,clip,VECTOR56,scratch,4*w,got,4);
        BAD(feed,x,y,w,3,clip,VECTOR56,scratch,4*w,got,4);
        BAD(feed,UINT32_MAX,y,w,h,clip,VECTOR56,scratch,4*w,got,4);
        BAD(feed,x,UINT32_MAX,w,h,clip,VECTOR56,scratch,4*w,got,4);
#if !VECTOR56
        BAD(feed,x,y,w,h,clip,1,scratch,4*w,got,4);
#endif
        clip[0]=1;
        BAD(feed,x,y,w,h,clip,VECTOR56,scratch,4*w,got,4);
    }
    for(unsigned k=0;k<2;k++){free(d.full[k]);free(d.buf[k]);}
    free(scratch);
}
static void files(void){
    enum {W=67,H=43,X=3,Y=5,C=63,R=37};
    uint16_t src[2][W*H],buf[2][7*(W+3)];
    files56 f={.rows=7};
    int32_t work[4*C];
    uint16_t clip[]={2,4096,65500,65535};
    phase55 ref[4];phase56 got[4];
    for(unsigned k=0;k<2;k++){
        const char *name=k?"synthetic-b":"synthetic-a";
        FILE *fp=fopen(name,"wbx");assert(fp);
        unsigned stride=W+k*3;
        assert(fputc(0,fp)==0);
        for(unsigned j=0;j<H;j++){
            for(unsigned i=0;i<W;i++)src[k][W*j+i]=rand56()>>16;
            assert(fwrite(src[k]+W*j,2,W,fp)==W);
            if(j!=H-1)for(unsigned i=0;i<2*(stride-W);i++)assert(fputc(0,fp)==0);
        }
        assert(!fclose(fp));
        int fd=open(name,O_RDONLY);
        assert(fd>=0 && !unlink(name));
        f.side[k]=(file56){fd,1,stride,buf[k],7*(W+3)};
    }
    assert(!pair55(src[0],W*H,src[1],W*H,W,W,H,X,Y,C,R,clip,0,work,2*C,ref,4));
#define READ() pair56_files(&f,W,H,X,Y,C,R,clip,VECTOR56,work,4*C,got,4)
    for(f.rows=1;f.rows<=7;f.rows++){
        assert(!READ() && !memcmp(got,ref,sizeof ref));file_tests++;
    }
    f.rows=7;
    memset(got,93,sizeof got);
    file56 good=f.side[1];
    for(unsigned i=0;i<11;i++){
        switch(i){
        case 0:f.side[1].fd=f.side[0].fd;break;
        case 1:f.side[1].fd=-1;break;
        case 2:f.side[1].buffer=buf[0];break;
        case 3:f.side[1].offset=UINT64_MAX;break;
        case 4:f.side[1].offset+=2*(W+5);break;
        case 5:f.side[1].samples=C;break;
        case 6:f.side[1].stride=C;break;
        case 7:f.side[1].buffer=(uint16_t*)work;break;
        case 8:f.side[1].buffer=(uint16_t*)got;break;
        case 9:f.side[1].samples=SIZE_MAX;break;
        case 10:f.rows=0;break;
        }
        assert(READ()==((i==2 || (i>=7 && i<=9))?P56_INVALID:P56_READ));unchanged(got);f.side[1]=good;
    }
    for(unsigned k=0;k<2;k++)assert(!close(f.side[k].fd));
}
int main(void){
    for(unsigned w=4;w<=67;w++)for(unsigned j=0;j<4;j++)trial(j%2,j/2,w,4+(w*7+j)%25,j);
    trial(1,1,37,19,0);
    trial(0,0,65536,5,1);trial(1,0,65535,7,2);
    trial(1,0,7,65536,1);trial(0,1,8,65535,2);
    files();
    printf("{\"success\":%u,\"rejected\":%u,\"file_success\":%u}\n",ok,fail,file_tests);
}
