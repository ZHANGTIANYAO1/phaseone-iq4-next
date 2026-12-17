#include "fat_range.h"

static unsigned u16(const unsigned char *p){return p[0]|(unsigned)p[1]<<8;}
static uint32_t u32(const unsigned char *p){return u16(p)|(uint32_t)u16(p+2)<<16;}

int fat89_range(const unsigned char b[512],uint64_t size,struct fat89_window *w){
    w->begin=w->bytes=0;
    unsigned spc=b[13],reserved=u16(b+14),copies=b[16];
    uint64_t sectors=u32(b+32),fat=u32(b+36);
    if(u16(b+510)!=0xaa55 || u16(b+11)!=512 || !spc || (spc&(spc-1)) || spc>128 ||
       !reserved || copies!=2 || u16(b+17) || u16(b+19) || u16(b+22) ||
       u16(b+40) || u16(b+42) || !fat || sectors>size/512) return 0;
    uint64_t data=reserved+copies*fat;
    if(data>=sectors)return 0;
    uint64_t clusters=(sectors-data)/spc;
    if(clusters<65525 || clusters>0x0fffffee || u32(b+44)<2 || u32(b+44)>=clusters+2)return 0;
    uint64_t blocks=(clusters+2+127)/128;
    if(blocks>fat)return 0;
    w->begin=(uint64_t)reserved*512;
    w->bytes=blocks*512;
    return 1;
}
