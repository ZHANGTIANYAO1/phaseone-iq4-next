/* Independent checks through the public callback API. */
#include "single.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static int read_rows(void *ctx, uint32_t first, uint32_t width,
                     uint32_t left, band57 *out) {
    uint32_t rows = left < 3 ? left : 3;
    const uint16_t *data = ctx;
    *out = (band57){data + (size_t)first*width, (size_t)rows*width,
                    width, first, rows};
    return 0;
}

static void check(uint32_t width, uint32_t x, uint32_t w, uint32_t y) {
    enum { height = 7 };
    uint16_t *data = malloc(sizeof *data * height * width);
    assert(data);
    uint64_t count[8] = {0}, total[8] = {0}, zeros[8] = {0}, full[8] = {0};
    for (uint32_t r=0; r<height; ++r) {
        for (uint32_t c=0; c<width; ++c) {
            int inside = x <= c && c < x+w && y <= r && r < y+5;
            unsigned k = (inside ? 0 : 4) + 2*(r%2) + c%2;
            uint16_t code = c == 0 ? 0 : c+1 == width ? UINT16_MAX :
                            (uint16_t)(37*c + 19*r);
            data[(size_t)r*width+c] = code;
            ++count[k];
            total[k] += code;
            zeros[k] += code == 0;
            full[k] += code == UINT16_MAX;
        }
    }
    stats57 out[8];
    assert(single57(read_rows,data,width,height,x,y,w,5,13,5013,out,8) == 0);
    for (unsigned i=0; i<8; ++i) {
        assert(out[i].n == count[i] && out[i].sum == total[i]);
        assert(out[i].zero == zeros[i] && out[i].full_code == full[i]);
    }
    free(data);
}

int main(void) {
    unsigned cases = 0;
    for (uint32_t x=0; x<2; ++x)
        for (uint32_t y=0; y<2; ++y)
            for (uint32_t w=8; w<16; ++w)
                for (uint32_t tail=0; tail<3; ++tail) {
                    check(x+w+tail,x,w,y);
                    ++cases;
                }
    check(65536,0,65536,0);
    check(65536,1,65534,1);
    check(65535,65531,4,0);
    printf("parity=%u\n",cases+3);
}
