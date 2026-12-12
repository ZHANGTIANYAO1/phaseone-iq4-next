/* SPDX-License-Identifier: MIT */
#include "ncm16.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Manually written wire fixture, independently of the encoder. */
static const uint8_t single[] = {
    'N','C','M','H', 12,0, 0x34,0x12, 42,0, 12,0,
    'N','C','M','0', 16,0, 0,0, 28,0, 14,0, 0,0,0,0,
    0,1,2,3,4,5,6,7,8,9,10,11,12,13
};

static const uint8_t chained[] = {
    'N','C','M','H', 12,0, 7,0, 74,0, 12,0,
    'N','C','M','0', 16,0, 28,0, 44,0, 14,0, 0,0,0,0,
    'N','C','M','0', 16,0, 0,0, 60,0, 14,0, 0,0,0,0,
    0,1,2,3,4,5,6,7,8,9,10,11,12,13, 0,0,
    14,15,16,17,18,19,20,21,22,23,24,25,26,27
};

static void put16(uint8_t *p, unsigned v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}

static int decode(const uint8_t *p, size_t size)
{
    struct ncm16_frame frames[NCM16_MAX_FRAMES];
    size_t count = 0, used = 0;
    uint16_t seq = 0;
    return ncm16_decode(p, size, frames, &count, &used, &seq);
}

static void fixtures(void)
{
    struct ncm16_frame out[NCM16_MAX_FRAMES];
    struct ncm16_frame input = { single + 28, 14 };
    uint8_t encoded[256];
    size_t count, used, i;
    uint16_t seq;
    assert(ncm16_decode(single, sizeof single, out, &count, &used, &seq) == NCM16_OK);
    assert(count == 1 && used == sizeof single && seq == 0x1234);
    assert(out[0].length == 14 && out[0].data == single + 28);
    assert(ncm16_encode(encoded, sizeof encoded, &input, 1, 0x1234, &used) == NCM16_OK);
    assert(used == sizeof single && memcmp(encoded, single, used) == 0);

    assert(ncm16_decode(chained, sizeof chained, out, &count, &used, &seq) == NCM16_OK);
    assert(count == 2 && used == sizeof chained && seq == 7);
    assert(out[0].data == chained + 44 && out[1].data == chained + 60);
    for (i = 0; i < sizeof single; ++i) assert(decode(single, i) != NCM16_OK);

    memcpy(encoded, single, sizeof single);
    memset(encoded + sizeof single, 0xa5, 20);
    assert(ncm16_decode(encoded, sizeof single + 20, out, &count, &used, &seq) == NCM16_OK);
    assert(used == sizeof single); /* USB transport padding is not an extra frame. */
}

static void invalid(void)
{
    uint8_t b[256];
    struct ncm16_frame out[NCM16_MAX_FRAMES];
    size_t count = 17, used = 17;
    uint16_t seq = 17;

#define RESET() memcpy(b, single, sizeof single)
    RESET(); b[0] = 'X'; assert(decode(b, sizeof single) == NCM16_FORMAT);
    RESET(); b[4] = 16; assert(decode(b, sizeof single) == NCM16_FORMAT);
    RESET(); put16(b + 8, 0); assert(decode(b, sizeof single) == NCM16_RANGE);
    RESET(); put16(b + 8, NCM16_MAX_BLOCK + 1); assert(decode(b, sizeof single) == NCM16_RANGE);
    RESET(); put16(b + 8, 100); assert(decode(b, sizeof single) == NCM16_TRUNCATED);
    RESET(); put16(b + 10, 0); assert(decode(b, sizeof single) == NCM16_FORMAT);
    RESET(); put16(b + 10, 13); assert(decode(b, sizeof single) == NCM16_RANGE);
    RESET(); b[15] = '1'; assert(decode(b, sizeof single) == NCM16_FORMAT); /* CRC is not negotiated. */
    RESET(); put16(b + 16, 12); assert(decode(b, sizeof single) == NCM16_FORMAT); /* No terminator. */
    RESET(); put16(b + 16, 18); assert(decode(b, sizeof single) == NCM16_RANGE);
    RESET(); put16(b + 18, 12); assert(decode(b, sizeof single) == NCM16_OVERLAP); /* NDP cycle. */
    RESET(); put16(b + 20, 12); assert(decode(b, sizeof single) == NCM16_OVERLAP);
    RESET(); put16(b + 20, 29); assert(decode(b, sizeof single) == NCM16_RANGE);
    RESET(); put16(b + 20, 0); assert(decode(b, sizeof single) == NCM16_FORMAT);
    RESET(); put16(b + 22, 0); assert(decode(b, sizeof single) == NCM16_FORMAT);
    RESET(); put16(b + 22, 13); assert(decode(b, sizeof single) == NCM16_RANGE);
    RESET(); put16(b + 22, 15); assert(decode(b, sizeof single) == NCM16_RANGE);
    RESET(); put16(b + 24, 28); assert(decode(b, sizeof single) == NCM16_FORMAT);

    memcpy(b, chained, sizeof chained);
    put16(b + 36, 44); /* Frame 2 aliases frame 1. */
    assert(decode(b, sizeof chained) == NCM16_OVERLAP);
    memcpy(b, chained, sizeof chained);
    put16(b + 36, 28); /* Frame 2 aliases table 2. */
    assert(decode(b, sizeof chained) == NCM16_OVERLAP);

    memset(out, 0, sizeof out);
    RESET(); b[0] = 'X';
    assert(ncm16_decode(b, sizeof single, out, &count, &used, &seq) == NCM16_FORMAT);
    assert(count == 0 && used == 0 && seq == 17 && out[0].data == NULL);
#undef RESET
}

static void capacity_and_roundtrip(void)
{
    uint8_t frame[NCM16_MAX_FRAME], b[NCM16_MAX_BLOCK];
    struct ncm16_frame in[NCM16_MAX_FRAMES], out[NCM16_MAX_FRAMES];
    size_t i, count, used, built;
    uint16_t seq;
    memset(frame, 0xa5, sizeof frame);
    for (i = 0; i < NCM16_MAX_FRAMES; ++i) {
        in[i].data = frame;
        in[i].length = 14 + i;
    }
    assert(ncm16_encode(b, sizeof b, in, NCM16_MAX_FRAMES, 0xffff, &built) == NCM16_OK);
    assert(ncm16_decode(b, built, out, &count, &used, &seq) == NCM16_OK);
    assert(count == NCM16_MAX_FRAMES && used == built && seq == 0xffff);
    for (i = 0; i < count; ++i)
        assert(out[i].length == in[i].length && !memcmp(out[i].data, in[i].data, in[i].length));
    assert(ncm16_encode(b, 1, in, 1, 0, &built) == NCM16_CAPACITY && built == 0);
    assert(ncm16_encode(b, sizeof b, in, 0, 0, &built) == NCM16_ARGUMENT);
    in[0].length = NCM16_MAX_FRAME;
    assert(ncm16_encode(b, sizeof b, in, 1, 0, &built) == NCM16_OK);
    assert(decode(b, built) == NCM16_OK);
    in[0].length = NCM16_MAX_FRAME + 1;
    assert(ncm16_encode(b, sizeof b, in, 1, 0, &built) == NCM16_RANGE);
    for (i = 0; i < NCM16_MAX_FRAMES; ++i) in[i].length = NCM16_MAX_FRAME;
    assert(ncm16_encode(b, sizeof b, in, NCM16_MAX_FRAMES, 0, &built) == NCM16_CAPACITY);
}

static uint32_t random_state = UINT32_C(0x29a4b517);
static uint32_t random32(void)
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

static void mutation_smoke(void)
{
    uint8_t b[512];
    struct ncm16_frame out[NCM16_MAX_FRAMES];
    size_t trial, i, count, used, received;
    uint16_t seq;
    for (trial = 0; trial < 100000; ++trial) {
        memcpy(b, chained, sizeof chained);
        memset(b + sizeof chained, 0, sizeof b - sizeof chained);
        for (i = 0; i < 1 + trial % 8; ++i) b[random32() % sizeof b] ^= (uint8_t)random32();
        received = random32() % (sizeof b + 1);
        if (ncm16_decode(b, received, out, &count, &used, &seq) == NCM16_OK) {
            assert(count > 0 && count <= NCM16_MAX_FRAMES && used <= received);
            for (i = 0; i < count; ++i) {
                assert(out[i].data >= b && out[i].data <= b + used);
                assert(out[i].length >= NCM16_MIN_FRAME && out[i].length <= NCM16_MAX_FRAME);
                assert(out[i].length <= (size_t)(b + used - out[i].data));
            }
        } else assert(count == 0 && used == 0);
    }
}

int main(void)
{
    fixtures();
    invalid();
    capacity_and_roundtrip();
    mutation_smoke();
    puts("NCM16 codec: fixtures, malformed chains/ranges/overlaps, capacity, 100000 mutation cases passed");
    return 0;
}
