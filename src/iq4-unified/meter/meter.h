#ifndef IQ4U_METER_H
#define IQ4U_METER_H
#include <stddef.h>
#include <stdint.h>
struct iq4u_meter {
    uint64_t sum[4], low[4], high[4];
};
int iq4u_scan(const uint16_t *pixels, size_t words, size_t stride, unsigned width,
              unsigned height, unsigned low, unsigned high, struct iq4u_meter *out);
#endif
