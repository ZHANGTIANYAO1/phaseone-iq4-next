#include "meter.h"
#include <stdio.h>
int main(void) {
    uint16_t data[79*12];
    for (unsigned i=0;i<79*12;i++) data[i]=(uint16_t)(i*1777U+17U);
    data[0]=1669;data[1]=64887;data[2]=65535;
    for (unsigned w=2;w<=78;w+=2) {
        struct iq4u_meter out={0},ref={0};
        for(unsigned y=0;y<12;y++)for(unsigned x=0;x<w;x++){
            unsigned k=(y&1)*2+(x&1),v=data[79*y+x];
            ref.sum[k]+=v;
            ref.low[k]+=v<=1669;
            ref.high[k]+=v>=64887;
        }
        if (iq4u_scan(data,79*12,79,w,12,1669,64887,&out)) return 1;
        for(unsigned k=0;k<4;k++)
            if(out.sum[k]!=ref.sum[k] || out.high[k]!=ref.high[k] || out.low[k]!=ref.low[k]) return 2;
    }
    puts("39 widths passed, including partial vector blocks");
    return 0;
}
