#include "single.h"
#include <stdlib.h>

typedef struct { uint32_t count[65536]; } histogram;

/* Absolute columns [x,end) of one validated row. Each disjoint
   65536-bin histogram must have room for the incoming counts. */
static inline void count58(const uint16_t *restrict row, uint32_t x, uint32_t end,
                           uint32_t *restrict even, uint32_t *restrict odd){
    if (x >= end) return;
    if (x & 1u) ++odd[row[x++]];
    while (end-x >= 8) {
        ++even[row[x]];   ++odd[row[x+1]];
        ++even[row[x+2]]; ++odd[row[x+3]];
        ++even[row[x+4]]; ++odd[row[x+5]];
        ++even[row[x+6]]; ++odd[row[x+7]];
        x += 8;
    }
    while (end-x >= 2) {
        ++even[row[x]]; ++odd[row[x+1]];
        x += 2;
    }
    if (x < end) ++even[row[x]];
}

static stats57 summarize(const histogram *t, uint32_t black, uint32_t white,
                         uint64_t samples) {
    const int64_t span = white - black;
    const uint32_t low = black + (white - black) / 100;
    const uint32_t levels[] = {0, 100, 1000, 50000, 99000, 99999, 100000};
    uint64_t q[7], rank[7];
    for (unsigned j=0; j<7; ++j) {
        q[j] = UINT64_MAX;
        rank[j] = j ? (samples * levels[j] + 99999) / 100000 : 1;
    }
    stats57 s = {0};
    unsigned next = 0;
    for (uint32_t i=0; i<65536; ++i) {
        uint64_t count = t->count[i];
        if (!count) continue;
        s.n += count;
        s.sum += count * i;
        int64_t d = (int64_t)i - black;
        if (d < 0) s.below_black += count;
        if (100*d <= span) s.below_or_equal_one += count;
        if (100*d >= 99*span) s.above_or_equal_99 += count;
        if (i >= white) s.at_or_above_white += count;
        /* Alternative conventions for comparisons only. */
        if (100*d <= white) s.white_as_span += count;
        if (100*i <= white) s.no_black += count;
        while (next < 7 && s.n >= rank[next]) q[next++] = i;
    }
    s.zero = t->count[0];
    s.equal_black = t->count[black];
    s.exact_low_boundary = t->count[low];
    s.exactly_white = t->count[white];
    s.above_white = s.at_or_above_white - s.exactly_white;
    s.full_code = t->count[65535];
    s.minimum = q[0]; s.p001 = q[1]; s.p01 = q[2]; s.median = q[3];
    s.p99 = q[4]; s.p99999 = q[5]; s.maximum = q[6];
    return s;
}

int single57(read57 read_band, void *context, uint32_t width, uint32_t height,
             uint32_t x, uint32_t y, uint32_t w, uint32_t h,
             uint32_t black, uint32_t white, stats57 *result, size_t slots) {
    if (!read_band || !result || (uintptr_t)result % _Alignof(stats57) ||
        slots < 8 || slots > (UINTPTR_MAX-(uintptr_t)result)/sizeof(*result) ||
        width > 65536 || height > 65536 || w < 4 || h < 4 ||
        w > width || h > height || x > width-w || y > height-h ||
        !black || white > 65535 || white < black || white-black < 100)
        return S57_INPUT;
    histogram *all = calloc(8, sizeof *all);
    if (!all) return S57_ALLOC;
    int rc = S57_BAND;
    for (uint32_t row=0; row<height;) {
        band57 b = {0};
        if (read_band(context,row,width,height-row,&b)) {
            rc = S57_READ;
            goto done;
        }
        uintptr_t addr = (uintptr_t)b.pixels;
        if (!addr || addr % _Alignof(uint16_t) || b.first_row != row ||
            !b.rows || b.rows > height-row || b.stride < width ||
            b.samples > (UINTPTR_MAX-addr)/sizeof(uint16_t) ||
            b.samples < (uint64_t)(b.rows-1)*b.stride+width) goto done;
        uintptr_t out = (uintptr_t)result;
        if (addr < out + slots*sizeof(*result) && out < addr + b.samples*sizeof(uint16_t))
            goto done;
        for (uint32_t j=0; j<b.rows; ++j) {
            uint32_t r = row+j;
            const uint16_t *line = b.pixels + (size_t)j*b.stride;
            uint32_t left = (r >= y && r < y+h) ? x : width;
            uint32_t right = left == width ? width : left+w;
            histogram *active = all + 2*(r&1), *margin = active+4;
            count58(line,0,left,margin[0].count,margin[1].count);
            count58(line,left,right,active[0].count,active[1].count);
            count58(line,right,width,margin[0].count,margin[1].count);
        }
        row += b.rows;
    }
    for (unsigned k=0; k<4; ++k) {
        uint64_t nr = (height+1-(k>>1))/2, nc = (width+1-(k&1))/2;
        uint64_t r = (h+1-((k>>1)^(y&1)))/2, c = (w+1-((k^x)&1))/2;
        result[k] = summarize(all+k,black,white,r*c);
        result[k+4] = summarize(all+k+4,black,white,nr*nc-r*c);
    }
    rc = 0;
done:
    free(all);
    return rc;
}
