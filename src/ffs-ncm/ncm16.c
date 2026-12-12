/* SPDX-License-Identifier: MIT */
#include "ncm16.h"
#include <string.h>

static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | (uint16_t)p[1] << 8);
}

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static size_t aligned4(size_t v)
{
    return (v + 3u) & ~(size_t)3u;
}

struct interval { size_t offset, length; };

static int overlaps(struct interval a, struct interval b)
{
    /* All intervals have already been range-checked to <= 16384. */
    return a.offset < b.offset + b.length && b.offset < a.offset + a.length;
}

int ncm16_encode(uint8_t *dst, size_t capacity,
                 const struct ncm16_frame *frames, size_t count,
                 uint16_t seq, size_t *used)
{
    size_t i, position, ndp_length, final_length;
    if (used) *used = 0;
    if (!dst || !frames || !used || count == 0 || count > NCM16_MAX_FRAMES)
        return NCM16_ARGUMENT;

    ndp_length = 8u + 4u * (count + 1u);
    position = 12u + ndp_length;
    for (i = 0; i < count; ++i) {
        if (!frames[i].data) return NCM16_ARGUMENT;
        if (frames[i].length < NCM16_MIN_FRAME || frames[i].length > NCM16_MAX_FRAME)
            return NCM16_RANGE;
        position = aligned4(position) + frames[i].length;
        if (position > NCM16_MAX_BLOCK) return NCM16_CAPACITY;
    }
    final_length = position;
    if (final_length > capacity) return NCM16_CAPACITY;

    memset(dst, 0, final_length);
    memcpy(dst, "NCMH", 4);
    put16(dst + 4, 12);
    put16(dst + 6, seq);
    put16(dst + 8, (uint16_t)final_length);
    put16(dst + 10, 12);
    memcpy(dst + 12, "NCM0", 4);
    put16(dst + 16, (uint16_t)ndp_length);
    /* Next NDP and final empty DPE already zeroed. */
    position = 12u + ndp_length;
    for (i = 0; i < count; ++i) {
        position = aligned4(position);
        put16(dst + 20u + i * 4u, (uint16_t)position);
        put16(dst + 22u + i * 4u, (uint16_t)frames[i].length);
        memcpy(dst + position, frames[i].data, frames[i].length);
        position += frames[i].length;
    }
    *used = final_length;
    return NCM16_OK;
}

int ncm16_decode(const uint8_t *src, size_t received,
                 struct ncm16_frame out[NCM16_MAX_FRAMES],
                 size_t *count, size_t *used, uint16_t *seq)
{
    struct interval tables[NCM16_MAX_FRAMES], payloads[NCM16_MAX_FRAMES];
    size_t ntable = 0, nframe = 0, block, next, i, j;
    if (count) *count = 0;
    if (used) *used = 0;
    if (!src || !out || !count || !used || !seq) return NCM16_ARGUMENT;
    if (received < 12) return NCM16_TRUNCATED;
    if (memcmp(src, "NCMH", 4) || get16(src + 4) != 12) return NCM16_FORMAT;
    block = get16(src + 8);
    if (block < 12 || block > NCM16_MAX_BLOCK) return NCM16_RANGE;
    if (block > received) return NCM16_TRUNCATED;
    next = get16(src + 10);
    if (next == 0) return NCM16_FORMAT;

    while (next) {
        size_t length, p;
        int terminated = 0;
        struct interval table;
        if (ntable == NCM16_MAX_FRAMES) return NCM16_CAPACITY;
        if (next < 12 || next % 4 || next > block || block - next < 12)
            return NCM16_RANGE;
        if (memcmp(src + next, "NCM0", 4)) return NCM16_FORMAT;
        length = get16(src + next + 4);
        if (length < 12 || length % 4 || length > block - next)
            return NCM16_RANGE;
        table.offset = next;
        table.length = length;
        for (i = 0; i < ntable; ++i)
            if (overlaps(table, tables[i])) return NCM16_OVERLAP;
        tables[ntable++] = table;

        for (p = next + 8; p < next + length; p += 4) {
            size_t offset = get16(src + p), bytes = get16(src + p + 2);
            if (offset == 0 && bytes == 0) { terminated = 1; break; }
            if (offset == 0 || bytes == 0) return NCM16_FORMAT;
            if (nframe == NCM16_MAX_FRAMES) return NCM16_CAPACITY;
            if (offset < 12 || offset % 4 || offset > block || bytes > block - offset ||
                bytes < NCM16_MIN_FRAME || bytes > NCM16_MAX_FRAME)
                return NCM16_RANGE;
            payloads[nframe].offset = offset;
            payloads[nframe++].length = bytes;
        }
        if (!terminated) return NCM16_FORMAT;
        /* Bytes following the terminator in this NDP must also be empty DPEs. */
        for (; p < next + length; p += 4)
            if (get16(src + p) || get16(src + p + 2)) return NCM16_FORMAT;
        next = get16(src + next + 6);
    }
    if (nframe == 0) return NCM16_FORMAT;

    for (i = 0; i < nframe; ++i) {
        for (j = 0; j < ntable; ++j)
            if (overlaps(payloads[i], tables[j])) return NCM16_OVERLAP;
        for (j = 0; j < i; ++j)
            if (overlaps(payloads[i], payloads[j])) return NCM16_OVERLAP;
    }
    for (i = 0; i < nframe; ++i) {
        out[i].data = src + payloads[i].offset;
        out[i].length = payloads[i].length;
    }
    *count = nframe;
    *used = block;
    *seq = get16(src + 6);
    return NCM16_OK;
}
