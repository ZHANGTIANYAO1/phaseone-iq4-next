#include "tile45.h"
#include "../../iq4-unified/noise/detail.h"
int nr45_tile(const struct nr45 *n,struct nr45_capture c,uint64_t id,const uint16_t *raw,
              uint16_t *derived,float black,float read_var,float slope,unsigned white){
    if(!nr45_allowed(n,c,id))return 0;
    if(iq4u_denoise(raw,derived,black,read_var,slope,white))return FP_INVALID;
    return nr45_allowed(n,c,id)?IQ4D_NR:FP_UNAVAILABLE;
}
