#include "../iq4-photo-tile-aarch64-01/tile.h"

#include <float.h>
#include <math.h>

enum {
    PHASE_SIDE = 256,
    PHASE_WORDS = PHASE_SIDE * PHASE_SIDE,
    PATCH_SIDE = 64,
    BLOCK_SIDE = 8,
    NOISE_COUNT = 16384,
    TEXTURE_COUNT = 1024,
    WORKSPACE_ALIGNMENT = 512
};

typedef struct { float re, im; } complex32;
typedef struct { double re, im; } complex64;

static const complex64 roots[PHASE_SIDE] = {
#include "../iq4-photo-tile-aarch64-01/twiddle.inc"
};

struct stats {
    float noise[NOISE_COUNT];
    float texture[TEXTURE_COUNT];
    float means[PATCH_SIDE];
};

struct work {
    union {
        struct stats stats;
        complex32 plane[PHASE_WORDS];
    } arena;
    _Alignas(WORKSPACE_ALIGNMENT) uint8_t stage[IQ4_PT_RAW_BYTES];
    complex32 line[PHASE_SIDE];
    complex64 gains[PHASE_WORDS];
};

_Static_assert(FLT_RADIX == 2 && FLT_MANT_DIG == 24 && DBL_MANT_DIG == 53,
               "IEEE binary32 and binary64 precision required");
_Static_assert(sizeof(struct work) == 2099200, "review scratch memory budget");
_Static_assert(offsetof(struct work, stage) == 524288, "review output offset");

size_t iq4_pt_workspace_bytes(void) { return sizeof(struct work); }
size_t iq4_pt_workspace_alignment(void) { return _Alignof(struct work); }

struct span { uintptr_t start, end; };

static int span(const void *pointer, size_t bytes, size_t alignment, struct span *out) {
    uintptr_t start = (uintptr_t)pointer;
    if (!start || start % alignment || !bytes || bytes > UINTPTR_MAX - start)
        return 0;
    out->start = start;
    out->end = start + bytes;
    return 1;
}

static int validate(const iq4_pt_request *r, const void *memory, size_t capacity,
                    const iq4_pt_result *result) {
    struct span spans[5];
    if (!span(r, sizeof(*r), _Alignof(iq4_pt_request), &spans[0]))
        return 0;
    if (r->stride_bytes < IQ4_PT_SIDE * 2u || (r->stride_bytes & 1u) ||
        (r->sensor_x & 1u) || (r->sensor_y & 1u) ||
        r->sensor_x > UINT32_MAX - (IQ4_PT_SIDE - 1u) ||
        r->sensor_y > UINT32_MAX - (IQ4_PT_SIDE - 1u) ||
        !r->tap_count || r->tap_count > IQ4_PT_MAX_TAPS ||
        !isfinite(r->sigma_floor) || r->sigma_floor < 0 || r->sigma_floor > 4096)
        return 0;
    uint64_t used = (IQ4_PT_SIDE - 1u) * (uint64_t)r->stride_bytes + IQ4_PT_SIDE * 2u;
    if (used > r->source_bytes || capacity < sizeof(struct work) ||
        !span(r->source, (size_t)used, 1, &spans[1]) ||
        !span(r->taps, r->tap_count * sizeof(*r->taps), _Alignof(iq4_pt_tap), &spans[2]) ||
        !span(memory, sizeof(struct work), _Alignof(struct work), &spans[3]) ||
        !span(result, sizeof(*result), _Alignof(iq4_pt_result), &spans[4]))
        return 0;
    for (unsigned i = 0; i < 5; ++i) {
        for (unsigned j = 0; j < i; ++j) {
            if (spans[i].start < spans[j].end && spans[j].start < spans[i].end)
                return 0;
        }
    }
    double total = 0;
    for (unsigned i = 0; i < r->tap_count; ++i) {
        const iq4_pt_tap *tap = &r->taps[i];
        if (tap->dx < -127 || tap->dx > 127 || tap->dy < -127 || tap->dy > 127 ||
            !isfinite(tap->weight) || tap->weight < 0 || tap->weight > 1)
            return 0;
        total += tap->weight;
    }
    return total >= 1.0 - 1e-12 && total <= 1.0 + 1e-12;
}

static uint32_t pixel(const iq4_pt_request *request, unsigned phase,
                      unsigned y, unsigned x) {
    size_t row = (2u * y + (phase >> 1)) * (size_t)request->stride_bytes;
    const uint8_t *p = request->source + row + 2u * (2u * x + (phase & 1u));
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

/* Heapsort gives a bounded worst case for any valid 16-bit tile. */
static void sift(float *values, unsigned root, unsigned count) {
    for (;;) {
        unsigned child = 2u * root + 1u;
        if (child >= count)
            return;
        if (child + 1u < count && values[child] < values[child + 1u])
            ++child;
        if (values[root] >= values[child])
            return;
        float old = values[root];
        values[root] = values[child];
        values[child] = old;
        root = child;
    }
}

static float median(float *values, unsigned count) {
    for (unsigned i = count / 2; i > 0; --i)
        sift(values, i - 1, count);
    for (unsigned i = count - 1; i > 0; --i) {
        float top = values[0];
        values[0] = values[i];
        values[i] = top;
        sift(values, 0, i);
    }
    return (values[count / 2 - 1] + values[count / 2]) * 0.5f;
}

static double mad(float *values, unsigned count) {
    float center = median(values, count);
    for (unsigned i = 0; i < count; ++i) {
        float delta = values[i] - center;
        values[i] = delta < 0 ? -delta : delta;
    }
    return (double)median(values, count);
}

static void estimate(const iq4_pt_request *r, struct stats *s, iq4_pt_result *result) {
    unsigned noise = 0, texture = 0;
    for (unsigned phase = 0; phase < 4; ++phase) {
        for (unsigned y = 0; y < PHASE_SIDE; y += PHASE_SIDE - PATCH_SIDE) {
            for (unsigned x = 0; x < PHASE_SIDE; x += PHASE_SIDE - PATCH_SIDE) {
                for (unsigned i = 0; i < PATCH_SIDE; i += 2) {
                    for (unsigned j = 0; j < PATCH_SIDE; j += 2) {
                        int32_t a = (int32_t)pixel(r, phase, y + i, x + j);
                        int32_t b = (int32_t)pixel(r, phase, y + i, x + j + 1);
                        int32_t c = (int32_t)pixel(r, phase, y + i + 1, x + j);
                        int32_t d = (int32_t)pixel(r, phase, y + i + 1, x + j + 1);
                        s->noise[noise++] = (float)(a - b - c + d) * 0.5f;
                    }
                }
                unsigned mean = 0;
                for (unsigned i = 0; i < PATCH_SIDE; i += BLOCK_SIDE) {
                    for (unsigned j = 0; j < PATCH_SIDE; j += BLOCK_SIDE) {
                        uint32_t sum = 0;
                        for (unsigned by = 0; by < BLOCK_SIDE; ++by) {
                            for (unsigned bx = 0; bx < BLOCK_SIDE; ++bx)
                                sum += pixel(r, phase, y + i + by, x + j + bx);
                        }
                        s->means[mean++] = (float)sum / (BLOCK_SIDE * BLOCK_SIDE);
                    }
                }
                float center = median(s->means, mean);
                for (unsigned i = 0; i < mean; ++i)
                    s->texture[texture++] = s->means[i] - center;
            }
        }
    }
    const double normal_mad = 0.6744897501960817;
    double sigma = mad(s->noise, noise) / normal_mad;
    if (sigma < r->sigma_floor)
        sigma = r->sigma_floor;
    if (sigma < 0.5)
        sigma = 0.5;
    double structure = mad(s->texture, texture) / normal_mad;
    double variance = structure * structure - sigma * sigma / 64.0;
    if (variance < 0)
        variance = 0;
    result->noise_sigma = sigma;
    result->texture_snr = variance / (sigma * sigma);
    result->regularization = 1.0 / (1.0 + result->texture_snr);
    if (result->regularization < 0.003)
        result->regularization = 0.003;
}

static void fft256(complex32 *values, int inverse) {
    for (unsigned i = 1, j = 0; i < PHASE_SIDE; ++i) {
        unsigned bit = PHASE_SIDE / 2;
        while (j & bit) {
            j ^= bit;
            bit >>= 1;
        }
        j ^= bit;
        if (i < j) {
            complex32 saved = values[i];
            values[i] = values[j];
            values[j] = saved;
        }
    }
    for (unsigned width = 2; width <= PHASE_SIDE; width *= 2) {
        unsigned half = width / 2;
        unsigned step = PHASE_SIDE / width;
        for (unsigned i = 0; i < PHASE_SIDE; i += width) {
            for (unsigned j = 0; j < half; ++j) {
                complex64 root = roots[j * step];
                float re = (float)root.re;
                float im = (float)(inverse ? -root.im : root.im);
                complex32 a = values[i + j];
                complex32 b = values[i + j + half];
                float br = re * b.re - im * b.im;
                float bi = re * b.im + im * b.re;
                values[i + j] = (complex32){a.re + br, a.im + bi};
                values[i + j + half] = (complex32){a.re - br, a.im - bi};
            }
        }
    }
}

static void fft2(complex32 *plane, complex32 *line, int inverse) {
    for (unsigned y = 0; y < PHASE_SIDE; ++y)
        fft256(plane + y * PHASE_SIDE, inverse);
    for (unsigned x = 0; x < PHASE_SIDE; ++x) {
        for (unsigned y = 0; y < PHASE_SIDE; ++y)
            line[y] = plane[y * PHASE_SIDE + x];
        fft256(line, inverse);
        for (unsigned y = 0; y < PHASE_SIDE; ++y)
            plane[y * PHASE_SIDE + x] = line[y];
    }
}

static double square_root(double value) {
#if defined(__clang__) || defined(__GNUC__)
    return __builtin_sqrt(value);
#else
    return sqrt(value);
#endif
}

static void prepare_filter(const iq4_pt_request *request, complex64 *gains, iq4_pt_result *result) {
    double peak_squared = 1;
    for (unsigned y = 0; y < PHASE_SIDE; ++y) {
        for (unsigned x = (y == 0); x < PHASE_SIDE; ++x) {
            double re = 0, im = 0;
            for (unsigned i = 0; i < request->tap_count; ++i) {
                const iq4_pt_tap *tap = &request->taps[i];
                unsigned index = (unsigned)((int)x * tap->dx + (int)y * tap->dy);
                complex64 root = roots[index & (PHASE_SIDE - 1)];
                re += tap->weight * root.re;
                im += tap->weight * root.im;
            }
            double magnitude_squared = re * re + im * im;
            double penalty = 4.0 - 2.0 * (roots[x].re + roots[y].re);
            double denominator = magnitude_squared + result->regularization * penalty;
            if (denominator < 1e-30)
                denominator = 1e-30;
            if (magnitude_squared > 4.0 * denominator * denominator)
                denominator = square_root(magnitude_squared) * 0.5;
            double gr = re / denominator;
            double gi = -im / denominator;
            double gain_squared = gr * gr + gi * gi;
            if (gain_squared > peak_squared)
                peak_squared = gain_squared;
            gains[y * PHASE_SIDE + x] = (complex64){gr, gi};
        }
    }
    result->peak_gain = square_root(peak_squared);
}

static void apply_filter(complex32 *restrict plane, const complex64 *restrict gains) {
    for (unsigned index = 1; index < PHASE_WORDS; ++index) {
        complex32 sample = plane[index];
        complex64 gain = gains[index];
        double out_re = sample.re * gain.re - sample.im * gain.im;
        double out_im = sample.re * gain.im + sample.im * gain.re;
        plane[index] = (complex32){(float)out_re, (float)out_im};
    }
}

static int restore_plane(const iq4_pt_request *r, struct work *work,
                         unsigned phase, iq4_pt_result *result) {
    complex32 *plane = work->arena.plane;
    uint64_t sum = 0;
    for (unsigned y = 0; y < PHASE_SIDE; ++y) {
        for (unsigned x = 0; x < PHASE_SIDE; ++x) {
            uint32_t value = pixel(r, phase, y, x);
            sum += value;
            plane[y * PHASE_SIDE + x] = (complex32){(float)value, 0};
        }
    }
    /* Center large RAW offsets before the float32 transform. The shift is
     * restored in double precision after the inverse normalization. */
    float offset = (float)((double)sum / (double)PHASE_WORDS);
    for (unsigned i = 0; i < PHASE_WORDS; ++i)
        plane[i].re -= offset;
    fft2(plane, work->line, 0);
    apply_filter(plane, work->gains);
    fft2(plane, work->line, 1);
    for (unsigned y = 0; y < PHASE_SIDE; ++y) {
        for (unsigned x = 0; x < PHASE_SIDE; ++x) {
            double value = (double)plane[y * PHASE_SIDE + x].re / (double)PHASE_WORDS + offset;
            if (!isfinite(value))
                return 0;
            uint32_t output;
            if (value < 0) {
                ++result->clip_low;
                output = 0;
            } else if (value > 65535) {
                ++result->clip_high;
                output = 65535;
            } else {
                output = (uint32_t)value;
                double fraction = value - output;
                if (fraction > 0.5 || (fraction == 0.5 && (output & 1u)))
                    ++output;
            }
            size_t word = (2u * y + (phase >> 1)) * IQ4_PT_SIDE + 2u * x + (phase & 1u);
            work->stage[2 * word] = (uint8_t)output;
            work->stage[2 * word + 1] = (uint8_t)(output >> 8);
        }
    }
    return 1;
}

int iq4_pt_run(const iq4_pt_request *request, void *workspace,
               size_t workspace_bytes, iq4_pt_result *result) {
    if (!validate(request, workspace, workspace_bytes, result))
        return IQ4_PT_FAULT;
    iq4_pt_result next = {0};
    next.peak_gain = 1;
    if (request->tap_count == 1 && request->taps[0].dy == 0 &&
        request->taps[0].dx == 0 && request->taps[0].weight == 1) {
        next.reason = IQ4_PT_IDENTITY;
        *result = next;
        return IQ4_PT_PASSTHROUGH;
    }
    struct work *work = workspace;
    estimate(request, &work->arena.stats, &next);
    if (next.texture_snr < 16) {
        next.reason = IQ4_PT_WEAK_TEXTURE;
        *result = next;
        return IQ4_PT_PASSTHROUGH;
    }
    prepare_filter(request, work->gains, &next);
    for (unsigned phase = 0; phase < 4; ++phase) {
        if (!restore_plane(request, work, phase, &next))
            return IQ4_PT_FAULT;
    }
    next.data = work->stage;
    next.bytes = IQ4_PT_RAW_BYTES;
    next.stride_bytes = IQ4_PT_SIDE * 2u;
    *result = next;
    return IQ4_PT_READY;
}
