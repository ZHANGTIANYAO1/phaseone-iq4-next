#include "warp.h"

int iw_warp_u8(const uint8_t *src,size_t sn,uint32_t w,uint32_t h,size_t ss,
              uint8_t *dst,size_t dn,size_t ds,unsigned c,const int32_t H[9]) {
    if (!src || !dst || !H || !w || !h || w>16384 || h>16384 ||
        (c!=1 && c!=3 && c!=4) || ss<(size_t)w*c || ds<(size_t)w*c ||
        ss>0x40000000ul || ds>0x40000000ul) return -1;
    size_t sr=(h-1)*(uint64_t)ss+(size_t)w*c;
    size_t dr=(h-1)*(uint64_t)ds+(size_t)w*c;
    uintptr_t sp=(uintptr_t)src,dp=(uintptr_t)dst;
    if (sn<sr || dn<dr || sp>UINTPTR_MAX-sr || dp>UINTPTR_MAX-dr ||
        (sp<dp+dr && dp<sp+sr)) return -1;
    const int64_t xmax=(int64_t)(w-1)<<16,ymax=(int64_t)(h-1)<<16;
    for (uint32_t y=0;y<h;++y) {
        int64_t nx=(int64_t)H[1]*y+H[2],ny=(int64_t)H[4]*y+H[5];
        int64_t de=(int64_t)H[7]*y+H[8];
        uint8_t *d=dst+y*ds;
        for (uint32_t x=0;x<w;++x,nx+=H[0],ny+=H[3],de+=H[6],d+=c) {
            /* Bounds above make these signed products fit int64, including
               all int32 coefficient combinations; avoid negative left shift. */
            int valid=de>0 && nx>=0 && ny>=0;
            int64_t u=valid?(de==65536?nx:(nx*65536)/de):-1;
            int64_t v=valid?(de==65536?ny:(ny*65536)/de):-1;
            if (u<0 || v<0 || u>xmax || v>ymax) {
                for (unsigned k=0;k<c;++k) d[k]=(c==4 && k==0)?255:0;
                continue;
            }
            uint32_t ix=(uint32_t)(u>>16),iy=(uint32_t)(v>>16);
            uint32_t jx=ix+1<w?ix+1:ix,jy=iy+1<h?iy+1:iy;
            unsigned a=((uint32_t)u>>8)&255,b=((uint32_t)v>>8)&255;
            unsigned w00=(256-a)*(256-b),w01=a*(256-b);
            unsigned w10=(256-a)*b,w11=a*b;
            const uint8_t *p00=src+iy*ss+(size_t)ix*c,*p01=src+iy*ss+(size_t)jx*c;
            const uint8_t *p10=src+jy*ss+(size_t)ix*c,*p11=src+jy*ss+(size_t)jx*c;
            for (unsigned k=0;k<c;++k)
                d[k]=(uint8_t)((p00[k]*w00+p01[k]*w01+p10[k]*w10+p11[k]*w11+32768)>>16);
        }
    }
    return 0;
}
