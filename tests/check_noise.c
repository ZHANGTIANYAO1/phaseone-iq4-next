#include "detail.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { side=512, count=side*side };
static uint16_t raw[count], output[count], saved[count];
int main(void) {
    for (unsigned i=0;i<count;i++)
        raw[i]=(uint16_t)(2000+500*(i%2)+200*((i/side)%2));
    memcpy(output,raw,sizeof raw);
    if (iq4u_denoise(raw,output,1024,64,0,65532) || memcmp(raw,output,sizeof raw)) return 1;
    const unsigned center=256*side+256, clipped=128*side+128;
    raw[center]+=20;
    raw[clipped]=65535;
    raw[clipped+2]+=20;
    raw[0]+=20;
    memcpy(saved,raw,sizeof raw);
    memcpy(output,raw,sizeof raw);
    if (iq4u_denoise(raw,output,1024,64,0,65532) || memcmp(raw,saved,sizeof raw)) return 1;
    if (output[center]>=raw[center] || output[center]<2000 ||
        output[0]!=raw[0] || output[clipped]!=65535 || output[clipped+2]!=raw[clipped+2]) return 1;
    if (iq4u_denoise(raw,raw,1024,64,0,65532)!=-1 ||
        iq4u_denoise(raw,output,1024,NAN,0,65532)!=-1) return 1;
    printf("synthetic denoise: isolated sample %u -> %u DN, border and clipped neighbors unchanged\n",
           (unsigned)raw[center],(unsigned)output[center]);
    return 0;
}
