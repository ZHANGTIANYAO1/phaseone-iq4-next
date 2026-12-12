#include "detail.h"

enum { side = 512, margin = 4, tile_bytes = side * side * sizeof(uint16_t) };

static float unit(float value) {
    return value > 1 ? 1 : value > 0 ? value : 0;
}

static void reduce_noise(const uint16_t *restrict source, uint16_t *restrict output,
                         float black, float read_var, float shot, unsigned white) {
    for (int row = margin; row < side - margin; ++row) {
        for (int col = margin; col < side - margin; ++col) {
            int index = row * side + col;
            const uint16_t *center = source + index;
            uint16_t base = output[index];
            if (*center >= white || base >= white) continue;
            float sum = 0, energy = 0, ring_sum = 0, ring_energy = 0;
            unsigned clipped = 0;
            for (int vertical = -2 * side; vertical <= 2 * side; vertical += 2 * side) {
                for (int horizontal = -2; horizontal <= 2; horizontal += 2) {
                    int offset = vertical + horizontal;
                    if (!offset) continue;
                    unsigned near = center[offset], far = center[2 * offset];
                    clipped |= near >= white || far >= white;
                    float delta = (float)near - *center;
                    float outer = (float)far - *center;
                    sum += delta;
                    energy += delta * delta;
                    ring_sum += outer;
                    ring_energy += outer * outer;
                }
            }
            if (clipped) continue;
            float mean = sum / 9;
            float signal = *center + mean - black;
            float noise = read_var + shot * (signal > 0 ? signal : 0);
            float inverse = 1.f / noise;
            float ring = (ring_energy - ring_sum * ring_sum * .125f) * (1.f / 7.f);
            float local = (energy - sum * mean) * .125f;
            float flat = unit((2.8f - ring * inverse) / 1.55f);
            float detail = unit((8.f - local * inverse) / 3.f);
            float difference = unit(.4f * mean * mean * inverse);
            float correction = .3f * flat * detail * difference * mean;
            float value = (float)base + correction;
            if (value >= 0.f && value + .5f < white) output[index] = (uint16_t)(value + .5f);
        }
    }
}

int iq4u_denoise(const uint16_t *source, uint16_t *output, float black,
                  float read_var, float shot, unsigned white) {
    uintptr_t input = (uintptr_t)source, target = (uintptr_t)output;
    if (!source || !output || ((input | target) & 1u) ||
        input > UINTPTR_MAX - tile_bytes || target > UINTPTR_MAX - tile_bytes ||
        (input < target + tile_bytes && target < input + tile_bytes) ||
        !(black >= 0 && black < white && white <= 65535 &&
          read_var >= 1e-6f && read_var <= 16777216 && shot >= 0 && shot <= 4096))
        return -1;
    reduce_noise(source, output, black, read_var, shot, white);
    return 0;
}
