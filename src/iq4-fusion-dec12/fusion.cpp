#include "iq4/image_core.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
extern "C" {
#include "../iq4-photo-tile-aarch64-01/tile.h"
}

extern "C" int restore_tile(const uint16_t *source, uint16_t *output, unsigned flags,
                            float black, float read_var, float shot, unsigned white,
                            const iq4_pt_tap *kernel, unsigned count, bool synchronized,
                            void *scratch, size_t capacity) {
    if (!source || !output || source == output || (flags & ~48u)) return -1;
    if ((flags & 32) && (!(black >= 0 && black < white && white <= 65535) ||
        !(read_var > 0 && read_var <= 16777216 && shot >= 0 && shot <= 4096))) return -1;
    const uint8_t *base = reinterpret_cast<const uint8_t *>(source);
    int applied = 0;
    if ((flags & 16) && synchronized) {
        iq4_pt_request request{base, IQ4_PT_RAW_BYTES, 1024, 0, 0, count, kernel, 0};
        iq4_pt_result result{};
        int status = iq4_pt_run(&request, scratch, capacity, &result);
        if (status < 0) return -1;
        if (status == IQ4_PT_READY) { base = result.data; applied = 16; }
    }
    std::memcpy(output, base, IQ4_PT_RAW_BYTES);
    if (!(flags & 32)) return applied;
    for (int row = 2; row < 510; ++row) {
        for (int col = 2; col < 510; ++col) {
            int pos = row * 512 + col;
            float sum = 0, squares = 0;
            bool clipped = false;
            for (int vertical = -1024; vertical <= 1024; vertical += 1024) {
                for (int horizontal = -2; horizontal <= 2; horizontal += 2) {
                    unsigned sample = source[pos + vertical + horizontal];
                    clipped |= sample >= white;
                    float delta = float(sample) - source[pos];
                    sum += delta;
                    squares += delta * delta;
                }
            }
            if (clipped) { output[pos] = source[pos]; continue; }
            float mean = sum / 9;
            float variance = std::max(0.f, (squares - sum * mean) / 8);
            float noise = read_var + shot * std::max(0.f, source[pos] + mean - black);
            float smooth = std::clamp(2.f - variance / noise, 0.f, 1.f);
            smooth *= std::clamp(1.5f - mean * mean / (3.f * noise), 0.f, 1.f);
            float value = output[pos] + smooth * (source[pos] + mean - output[pos]);
            output[pos] = static_cast<uint16_t>(std::clamp(value + .5f, 0.f, 65535.f));
        }
    }
    return applied | 32;
}

extern "C" int export_rgb(const uint8_t *input, uint8_t *output, unsigned width, unsigned height,
                          const char *cube, double strength, unsigned mask, double *rect) {
    if (!input || !output || !width || !height || !rect || mask > 4) return -1;
    try {
        iq4::JpegLutStore store;
        if (cube) { store.importAndSelect(cube); store.setStrength(strength); store.setEnabled(true); }
        auto snapshot = store.snapshot();
        iq4::Rect frame{0, 0, double(width), double(height)};
        auto geometry = iq4::maskGeometry(frame, frame, {}, iq4::MaskMode(mask), true, false);
        auto crop = geometry.visible ? geometry.sourceFrame : frame;
        rect[0] = crop.x; rect[1] = crop.y; rect[2] = crop.width; rect[3] = crop.height;
        for (size_t offset = 0; offset < size_t(width) * height * 3; offset += 3) {
            auto pixel = snapshot->apply({input[offset]/255.,input[offset+1]/255.,input[offset+2]/255.});
            auto encoded = iq4::quantizeSrgb8(pixel);
            std::memcpy(output + offset, encoded.data(), 3);
        }
        return 0;
    } catch (...) { return -1; }
}
