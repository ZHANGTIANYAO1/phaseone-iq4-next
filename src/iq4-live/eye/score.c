#include "score.h"
#include <float.h>

enum { min_radius = 6, max_radius = 48, max_line = 2 * max_radius - 1 };

static float gaussian(float first, float middle, float last) {
    return .209453612566f * (first + last) + .581092774868f * middle;
}

static int usable(const uint8_t *pixels, size_t stride, unsigned side) {
    uint64_t sum = 0, squares = 0;
    unsigned clipped = 0;
    for (unsigned row = 0; row < side; ++row) {
        for (unsigned col = 0; col < side; ++col) {
            unsigned value = pixels[row * stride + col];
            sum += value;
            squares += value * value;
            clipped += value < 5 || value > 250;
        }
    }
    uint64_t count = side * side;
    return clipped * 4 <= count && squares * count - sum * sum >= 49 * count * count;
}

static float energy(const uint8_t *pixels, size_t stride, unsigned side) {
    float horizontal[3][max_line], blurred[3][max_line];
    double total = 0;
    unsigned length = side - 2;
    for (unsigned row = 0; row < side; ++row) {
        const uint8_t *line = pixels + row * stride;
        float *current = horizontal[row % 3];
        for (unsigned col = 0; col < length; ++col)
            current[col] = gaussian(line[col], line[col+1], line[col+2]);
        if (row < 2) continue;
        const float *first = horizontal[(row+1)%3], *middle = horizontal[(row+2)%3];
        float *bottom = blurred[row%3];
        for (unsigned col = 0; col < length; ++col)
            bottom[col] = gaussian(first[col], middle[col], current[col]);
        if (row < 4) continue;
        const float *top = blurred[(row+1)%3], *center = blurred[(row+2)%3];
        for (unsigned col = 1; col+1 < length; ++col) {
            float dx = (top[col+1]-top[col-1]) + 2*(center[col+1]-center[col-1])
                       + (bottom[col+1]-bottom[col-1]);
            float dy = (bottom[col-1]-top[col-1]) + 2*(bottom[col]-top[col])
                       + (bottom[col+1]-top[col+1]);
            total += dx*dx + dy*dy;
        }
    }
    return (float)(total / (64u * (side-4) * (side-4)));
}

int iq4u_eye_score(const uint8_t *gray, size_t bytes, unsigned width, unsigned height,
                   unsigned stride, unsigned x, unsigned y, unsigned radius, float *score) {
    if (!gray || !score || !width || !height || stride < width || x >= width || y >= height ||
        radius < min_radius || radius > max_radius || x < radius || y < radius ||
        width - x <= radius || height - y <= radius || bytes < width ||
        height-1 > (bytes-width) / stride || (uintptr_t)gray > UINTPTR_MAX - bytes ||
        (uintptr_t)score % _Alignof(float) || (uintptr_t)score > UINTPTR_MAX - sizeof(float) ||
        ((uintptr_t)score < (uintptr_t)gray + bytes &&
         (uintptr_t)gray < (uintptr_t)score + sizeof(float))) return -1;
    unsigned side = 2*radius + 1;
    const uint8_t *pixels = gray + (size_t)(y-radius)*stride + (x-radius);
    if (!usable(pixels, stride, side)) return -1;
    float candidate = energy(pixels, stride, side);
    if (candidate < 2.f) return -1;
    *score = candidate;
    return 0;
}

int iq4u_eye_peak(const float *scores, unsigned count) {
    if (!scores || count < 3 || count > 15 || (uintptr_t)scores % _Alignof(float) ||
        (uintptr_t)scores > UINTPTR_MAX - count * sizeof(float)) return -1;
    unsigned best = 0;
    float second = 0;
    for (unsigned index = 0; index < count; ++index) {
        float value = scores[index];
        if (!(value >= 2.f && value <= FLT_MAX)) return -1;
        if (value > scores[best]) {
            second = scores[best];
            best = index;
        } else if (index && value > second) second = value;
    }
    if (best == 0 || best == count-1 || scores[best] < 1.08 * second) return -1;
    for (unsigned index = 1; index < count; ++index) {
        if (index <= best && scores[index] < .95 * scores[index-1]) return -1;
        if (index > best && scores[index] > 1.05 * scores[index-1]) return -1;
    }
    return (int)best;
}
