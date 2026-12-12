#include "meter.h"

#ifdef IQ4U_ASM
void iq4u_meter_blocks(const uint16_t *, size_t, unsigned, unsigned, uint32_t *);
#endif

int iq4u_scan(const uint16_t *pixels, size_t words, size_t stride, unsigned width,
              unsigned height, unsigned low, unsigned high, struct iq4u_meter *out) {
    if (!out || !pixels || (uintptr_t)pixels % _Alignof(uint16_t) || !width || !height ||
        width > 65534 || height > 65534 || ((width|height)&1) || stride < width ||
        high > 65535 || low >= high || words < width ||
        words > (UINTPTR_MAX-(uintptr_t)pixels)/sizeof(uint16_t) ||
        height-1 > (words-width)/stride) return -1;
    struct iq4u_meter result = {0};
    for (unsigned row = 0; row < height; ++row) {
        const uint16_t *line = pixels + row * stride;
        uint32_t values[6] = {0};
        unsigned column = 0;
#ifdef IQ4U_ASM
        iq4u_meter_blocks(line, width/16, low, high, values);
        column = width & ~15u;
#endif
        for (; column < width; column += 2) {
            unsigned even = line[column], odd = line[column+1];
            values[0] += even;
            values[1] += odd;
            values[2] += even <= low;
            values[3] += odd <= low;
            values[4] += even >= high;
            values[5] += odd >= high;
        }
        for (unsigned phase = 0; phase < 2; ++phase) {
            unsigned slot = (row&1)*2+phase;
            result.sum[slot] += values[phase];
            result.low[slot] += values[phase+2];
            result.high[slot] += values[phase+4];
        }
    }
    *out = result;
    return 0;
}
