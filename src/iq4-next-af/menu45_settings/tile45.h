#ifndef IQ4_TILE45_H
#define IQ4_TILE45_H
#include "nr45.h"
/* Output is a separate, pre-initialized 512x512 tile (possibly stabilized).
 * Caller retains the source, discards output on errors and rechecks admission
 * at publication. No output bytes are changed when the preference is off. */
int nr45_tile(const struct nr45 *,struct nr45_capture,uint64_t id,const uint16_t *raw,
              uint16_t *derived,float black,float read_var,float slope,unsigned white);
#endif
