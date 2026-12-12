#include "encode.h"

/* Native format 8 packs MSB-first bits in little-endian 32-bit words. */
static const unsigned modes[] = {8, 7, 6, 9, 11, 10, 5, 12, 14, 13};

struct stream {
    unsigned char *destination;
    uint64_t bits;
    unsigned pending;
    size_t bytes;
};

static void word(struct stream *out, uint32_t value) {
    unsigned char *p = out->destination + out->bytes;
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
    p[2] = (unsigned char)(value >> 16);
    p[3] = (unsigned char)(value >> 24);
    out->bytes += 4;
}

static void bits(struct stream *out, uint32_t value, unsigned width) {
    out->bits = (out->bits << width) | value;
    out->pending += width;
    if (out->pending >= 32) {
        out->pending -= 32;
        word(out, (uint32_t)(out->bits >> out->pending));
    }
}

size_t iq4_codec8_row_capacity(uint32_t width) {
    if (width < 8 || width > 14308)
        return 0;
    size_t maximum_bits = (size_t)width * 16 + (width / 8u) * 12;
    return (maximum_bits + 31) / 32 * 4 + 4;
}

static unsigned selector_width(unsigned mode, unsigned previous) {
    if (mode == previous)
        return 1;
    unsigned zeros = 1 + mode / 2;
    return zeros + (zeros < 5) + 1;
}

static unsigned choose(unsigned previous, int minimum, int maximum) {
    unsigned best = 8; /* mode index 8 encodes absolute 16-bit pixels */
    unsigned cost = selector_width(best, previous) + 64;
    for (unsigned i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i) {
        unsigned mode = modes[i];
        if (mode == 14)
            continue;
        int half = 1 << (mode - 1);
        unsigned bits_used = selector_width(i, previous) + 4 * mode;
        if (minimum >= 1 - half && maximum <= half && bits_used < cost) {
            best = i;
            cost = bits_used;
        }
    }
    return best;
}

static void choose_group(struct stream *out, const uint16_t *source,
                         const int *predictors, unsigned *previous) {
    for (unsigned phase = 0; phase < 2; ++phase) {
        int predictor = predictors[phase];
        int min = 65535, max = -65535;
        for (unsigned col = phase; col < 8; col += 2) {
            int delta = (int)source[col] - predictor;
            predictor = source[col];
            if (delta < min)
                min = delta;
            if (delta > max)
                max = delta;
        }
        unsigned selected = choose(previous[phase], min, max);
        if (selected == previous[phase]) {
            bits(out, 1, 1);
        } else {
            unsigned zeros = 1 + selected / 2;
            uint32_t suffix = (zeros < 5 ? 2u : 0u) | (selected & 1u);
            bits(out, suffix, selector_width(selected, previous[phase]));
        }
        previous[phase] = selected;
    }
}

size_t iq4_codec8_encode_row(const uint16_t *source, uint32_t width,
                            unsigned char *destination, size_t capacity) {
    size_t required = iq4_codec8_row_capacity(width);
    if (!source || !destination || !required || capacity < required)
        return 0;
    uintptr_t from = (uintptr_t)source, to = (uintptr_t)destination;
    size_t input_bytes = (size_t)width * sizeof(*source);
    if (input_bytes > UINTPTR_MAX - from || required > UINTPTR_MAX - to ||
        (from < to + required && to < from + input_bytes))
        return 0;

    struct stream out = {destination, 0, 0, 0};
    int predictors[2] = {0, 0};
    unsigned previous[2] = {10, 10};
    unsigned grouped = width & ~7u;
    for (unsigned col = 0; col < grouped; ++col) {
        if (!(col & 7u))
            choose_group(&out, source + col, predictors, previous);
        unsigned phase = col & 1u;
        unsigned mode = modes[previous[phase]];
        int pixel = source[col];
        if (mode == 14) {
            bits(&out, (uint32_t)pixel, 16);
        } else {
            int residual = pixel - predictors[phase] - 1 + (1 << (mode - 1));
            bits(&out, (uint32_t)residual, mode);
        }
        predictors[phase] = pixel;
    }
    for (unsigned col = grouped; col < width; ++col)
        bits(&out, source[col], 16);
    if (out.pending)
        word(&out, (uint32_t)(out.bits << (32 - out.pending)));
    word(&out, (uint32_t)(out.bytes + 4));
    return out.bytes;
}
