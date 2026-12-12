/* Test-only syscall substitution; production source uses POSIX pread. */
#define _DARWIN_C_SOURCE 1
#define _POSIX_C_SOURCE 200809L
#include <unistd.h>
#include <assert.h>
#if defined(__aarch64__) && defined(__ARM_NEON) && !defined(P56_SCALAR)
#define VECTOR56 1
#else
#define VECTOR56 0
#endif
#ifdef NDEBUG
#error Assertions required
#endif

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
static int fault,calls,writer;
static ssize_t simulated_read(int fd,void *p,size_t n,off_t off){
    if(++calls==4){
        switch(fault){
        case 1:errno=EINTR;return -1;
        case 2:return pread(fd,p,n/2,off);
        case 3:return 0;
        case 4:errno=EIO;return -1;
        case 5:assert(pwrite(writer,"!",1,512)==1);break;
        }
    }
    return pread(fd,p,n,off);
}
#define pread simulated_read
#include "source.c"
#undef pread
int main(void){
    uint16_t in[2][8*16],clip[]={4000,3000,2000,1000};
    int32_t work[4*16];
    files56 f={.rows=8};
    int tmp[2];
    for(unsigned k=0;k<2;k++){
        const char *name=k?"fault-a":"fault-b";
        tmp[k]=open(name,O_CREAT|O_EXCL|O_RDWR,0600);
        assert(tmp[k]>=0 && !ftruncate(tmp[k],512));
        int fd=open(name,O_RDONLY);
        assert(fd>=0 && !unlink(name));
        f.side[k]=(file56){fd,0,16,in[k],128};
    }
    writer=tmp[1];
    phase56 ref[4],out[4],poison[4];
    memset(poison,97,sizeof poison);
    for(fault=0;fault<=5;fault++){
        memcpy(out,poison,sizeof out);calls=0;
        int rc=pair56_files(&f,16,16,0,0,16,16,clip,VECTOR56,work,64,out,4);
        if(!fault)memcpy(ref,out,sizeof ref);
        if(fault<=2){
            assert(!rc && calls==4+(fault!=0) && !memcmp(ref,out,sizeof out));
        }else{
            assert(rc==P56_READ && calls==4 && !memcmp(poison,out,sizeof out));
            if(fault==5)assert(lseek(writer,0,SEEK_END)==513);
        }
    }
    for(unsigned k=0;k<2;k++){assert(!close(f.side[k].fd));assert(!close(tmp[k]));}
    puts("{\"normal\":1,\"retry_eintr\":1,\"retry_short\":1,\"reject_eof\":1,\"reject_eio\":1,\"reject_final_resize\":1}");
}
