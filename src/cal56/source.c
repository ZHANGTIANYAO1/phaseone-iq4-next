#define _DARWIN_C_SOURCE 1
#define _POSIX_C_SOURCE 200809L
#include "source.h"
#include <errno.h>
#include <unistd.h>
#include <sys/stat.h>
#include <limits.h>
#include <fcntl.h>
_Static_assert(sizeof(off_t)==8,"64-bit offsets required");
static int files56_read(void *context,uint32_t x,uint32_t y,uint32_t w,
                 uint32_t remaining,strip56 pair[2]){
    const files56 *s=context;
    if(!s || !pair || !s->rows || !w || !remaining ||
       x>65536 || y>65536 || w>65536-x || remaining>65536-y)return -1;
    uint32_t rows=s->rows<remaining?s->rows:remaining;
    struct stat st[2];
    uint64_t pos[2];
    size_t bytes[2];
    for(unsigned k=0;k<2;k++){
        const file56 *t=s->side+k;
        int flags=fcntl(t->fd,F_GETFL);
        if(flags<0 || (flags&O_ACCMODE)!=O_RDONLY ||
           fstat(t->fd,st+k) || !S_ISREG(st[k].st_mode) || st[k].st_size<0 ||
           !t->buffer || (uintptr_t)t->buffer%2 || t->stride<x+w ||
           t->samples>(UINTPTR_MAX-(uintptr_t)t->buffer)/2)return -1;
        uint64_t n=(uint64_t)(rows-1)*t->stride+w;
        uint64_t first=2*((uint64_t)y*t->stride+x),size=(uint64_t)st[k].st_size;
        if(n>t->samples || first>size || t->offset>size-first ||
           n>(size-first-t->offset)/2)return -1;
        pos[k]=first+t->offset;
        bytes[k]=(size_t)n*2;
    }
    if(st[0].st_dev==st[1].st_dev && st[0].st_ino==st[1].st_ino)return -1;
    uintptr_t a=(uintptr_t)s->side[0].buffer,b=(uintptr_t)s->side[1].buffer;
    if(a<b?b-a<bytes[0]:a-b<bytes[1])return -1;
    for(unsigned k=0;k<2;k++){
        const file56 *t=s->side+k;
        size_t done=0;
        while(done<bytes[k]){
            size_t n=bytes[k]-done;
            if(n>1048576)n=1048576;
            ssize_t got=pread(t->fd,(unsigned char *)t->buffer+done,n,(off_t)(pos[k]+done));
            if(got<0 && errno==EINTR)continue;
            if(got<=0)return -1;
            done+=(size_t)got;
        }
        pair[k]=(strip56){t->buffer,bytes[k]/2,t->stride,x,y,w,rows};
    }
    return 0;
}
static int same_file(const struct stat *a,const struct stat *b){
#if defined(__APPLE__)
    struct timespec m=a->st_mtimespec,n=b->st_mtimespec,c=a->st_ctimespec,d=b->st_ctimespec;
#else
    struct timespec m=a->st_mtim,n=b->st_mtim,c=a->st_ctim,d=b->st_ctim;
#endif
    return a->st_dev==b->st_dev && a->st_ino==b->st_ino && a->st_size==b->st_size &&
           m.tv_sec==n.tv_sec && m.tv_nsec==n.tv_nsec && c.tv_sec==d.tv_sec && c.tv_nsec==d.tv_nsec;
}
int pair56_files(const files56 *files,uint32_t width,uint32_t height,
    uint32_t x,uint32_t y,uint32_t w,uint32_t h,const uint16_t clip[4],
    uint32_t neon,int32_t *scratch,size_t count,phase56 *result,size_t slots){
    if(!files || (uintptr_t)files%_Alignof(files56) || slots<4 ||
       slots>SIZE_MAX/sizeof(phase56) || count>SIZE_MAX/4)return P56_INVALID;
    files56 s=*files;
    const uintptr_t a[]={ (uintptr_t)files,(uintptr_t)clip,(uintptr_t)scratch,
        (uintptr_t)result,(uintptr_t)s.side[0].buffer,(uintptr_t)s.side[1].buffer };
    const size_t cap[]={sizeof s,4,count,slots,s.side[0].samples,s.side[1].samples};
    const size_t unit[]={1,2,4,sizeof(phase56),2,2};
    const size_t align[]={1,2,4,_Alignof(phase56),2,2};
    for(unsigned i=0;i<6;i++){
        if(!a[i] || a[i]%align[i] || !cap[i] || cap[i]>(UINTPTR_MAX-a[i])/unit[i])return P56_INVALID;
        for(unsigned j=0;j<i;j++)
            if(a[i]<a[j]+cap[j]*unit[j] && a[j]<a[i]+cap[i]*unit[i])return P56_INVALID;
    }
    struct stat before[2];
    for(unsigned i=0;i<2;i++){
        const file56 *t=s.side+i;
        if(t->stride<width || fstat(t->fd,before+i) || before[i].st_size<0 || !height ||
           height>65536 || width>65536 || t->offset>(uint64_t)before[i].st_size ||
           (uint64_t)(height-1)*t->stride+width>((uint64_t)before[i].st_size-t->offset)/2)return P56_READ;
    }
    phase56 pending[4];
    int rc=pair56(files56_read,&s,width,height,x,y,w,h,clip,neon,scratch,count,pending,4);
    if(rc)return rc;
    for(unsigned i=0;i<2;i++){
        struct stat after;
        if(fstat(s.side[i].fd,&after) || !same_file(before+i,&after))return P56_READ;
    }
    for(unsigned k=0;k<4;k++)result[k]=pending[k];
    return 0;
}
