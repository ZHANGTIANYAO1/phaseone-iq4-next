#include "cube_lut_133/lut.h"
#include "double_exposure_mix_74/mix.h"
#include "film_grain_143/grain.h"
#include "halation_142/glow.h"
#include "jpeg_8k_80/downsample.h"
#include "jpeg_crop_112/crop.h"
#include "jpeg_crop_112/settings.h"
#include "jpeg_metadata_97/metadata.h"
#include "perspective_90/resample.h"
#include "ratio_mask_settings.h"
#include <turbojpeg.h>
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <vector>

extern "C" {
const char *iq4_grain_store_test_143_root = ".";
const char *iq4_jpeg_crop_settings_test_112_root = ".";
const char *iq4_ratio_settings_test_root = ".";
int iq4_grain_store_test_143_ubifs = 1;
int iq4_jpeg_crop_settings_test_112_ubifs = 1;
int iq4_ratio_settings_test_ubifs = 1;
int iq4_grain_store_test_143_fault(unsigned) { return 0; }
int iq4_jpeg_crop_settings_test_112_fault(unsigned) { return 0; }
int iq4_ratio_settings_test_fault(unsigned) { return 0; }
}

namespace {
using Bytes = std::vector<uint8_t>;
using Codec = std::unique_ptr<void, decltype(&tj3Destroy)>;

void require(bool ok, const char *reason) {
    if (!ok) throw std::runtime_error(reason);
}

uint32_t number(const char *value, uint32_t limit = UINT32_MAX) {
    uint32_t parsed = 0;
    auto end = value + std::strlen(value);
    auto result = std::from_chars(value, end, parsed);
    require(result.ec == std::errc() && result.ptr == end && parsed <= limit, "invalid option");
    return parsed;
}

Bytes read_input(const char *path, size_t limit, bool exact = true) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    auto size = file.tellg();
    require(size > 0 && size_t(size) <= limit && (!exact || size_t(size) == limit), "input length");
    Bytes bytes(static_cast<size_t>(size));
    file.seekg(0);
    require(bool(file.read(reinterpret_cast<char *>(bytes.data()), size)), "short read");
    return bytes;
}

void write_output(const char *name, const uint8_t *bytes, size_t count) {
    std::ofstream file(name, std::ios::binary);
    file.write(reinterpret_cast<const char *>(bytes), count);
    file.close();
    require(bool(file), "output failed");
}

uint64_t acquire_lut(const char *path, unsigned strength) {
    if (!std::strcmp(path, "-")) return 0;
    auto bytes = read_input(path, 16u << 20, false);
    unsigned error = 0;
    std::unique_ptr<Iq4Cube133, decltype(&iq4_cube_free_133)> cube(
        iq4_cube_parse_133(reinterpret_cast<const char *>(bytes.data()), bytes.size(), &error),
        iq4_cube_free_133);
    require(cube != nullptr, "invalid LUT");
    Iq4LutLease133 reservation;
    reservation.key = iq4_lut_reserve_139(cube.get());
    require(reservation.key != 0, "LUT slots full");
    cube.release();
    require(iq4_lut_commit_139(reservation.key, IQ4_LUT_JPEG133, strength), "LUT commit");
    reservation.key = 0;
    auto key = iq4_lut_capture_133();
    require(key != 0 || strength == 0, "LUT capture");
    return key;
}

unsigned resolve_crop(unsigned choice, unsigned ratio) {
    Iq4RatioMaskSettings settings{ratio, 65, ratio ? ratio : 1};
    require(!iq4_ratio_settings_save_01(&settings) && !iq4_jpeg_crop_settings_save_112(choice),
            "crop settings save");
    Iq4RatioMaskSettings captured{};
    unsigned stored = 0;
    require(!iq4_ratio_settings_load_01(&captured) && !iq4_jpeg_crop_settings_load_112(&stored),
            "crop settings load");
    return stored == IQ4_JPEG_CROP_FOLLOW_MASK112 ? captured.mode : stored;
}

void composite(Bytes &pixels, unsigned width, unsigned height, const char *overlay, unsigned opacity) {
    if (!std::strcmp(overlay, "-")) return;
    auto first = read_input(overlay, pixels.size());
    Iq4DoubleRgb24Input74 previous{first.data(), first.size(), 3u * width, width, height};
    Iq4DoubleRgb24Input74 current{pixels.data(), pixels.size(), 3u * width, width, height};
    Iq4DoubleRgb24Output74 merged{pixels.data(), pixels.size(), 3u * width, width, height};
    require(iq4_double_mix_rgb24_74(&previous, &current, &merged, opacity), "double exposure");
}

void fit4k(Bytes &pixels, unsigned &width, unsigned &height) {
    if (width <= 3840 && height <= 3840) return;
    unsigned fit_width, fit_height;
    size_t bytes;
    require(iq4_jpeg8k80_fit4k_shape_80(width, height, &fit_width, &fit_height, &bytes), "4K shape");
    Bytes scaled(bytes);
    require(iq4_jpeg8k80_fit4k_rgb_80(pixels.data(), pixels.size(), width, height,
                                      scaled.data(), scaled.size()), "4K scale");
    pixels.swap(scaled);
    width = fit_width;
    height = fit_height;
}

void perspective(Bytes &pixels, unsigned width, unsigned height, int tenths, unsigned focal) {
    if (!tenths) return;
    auto long_edge = std::max(width, height), short_edge = std::min(width, height);
    require(3 * long_edge == 4 * short_edge, "perspective needs upright full-frame 4:3 or 3:4 pixels");
    Pc90Plan plan{};
    const int rotation = width < height ? 90 : 0;
    require(pc90_plan_oriented(rotation, float(tenths) / 10.f, float(focal), 53.4f, 40.f, &plan),
            "invalid lens or perspective");
    for (const auto &point : plan.point) {
        Pc90Point sensor{};
        require(pc90_sensor_point(rotation, point, &sensor), "perspective guide");
    }
    Bytes corrected(pixels.size());
    require(pc91_resample(pixels.data(), corrected.data(), width, height, &plan, []{ return 1; }),
            "perspective sampling");
    pixels.swap(corrected);
}

void encode(const Bytes &pixels, int width, int height, int quality, uint32_t timestamp) {
    Codec encoder(tj3Init(TJINIT_COMPRESS), tj3Destroy);
    require(encoder && !tj3Set(encoder.get(), TJPARAM_SUBSAMP, TJSAMP_444)
            && !tj3Set(encoder.get(), TJPARAM_QUALITY, quality)
            && !tj3Set(encoder.get(), TJPARAM_NOREALLOC, 1), "encoder setup");
    size_t bytes = tj3JPEGBufSize(width, height, TJSAMP_444);
    require(bytes > 0, "JPEG bound");
    Bytes jpeg(bytes);
    uint8_t *packet = jpeg.data();
    require(!tj3Compress8(encoder.get(), pixels.data(), width, 0, height, TJPF_RGB, &packet, &bytes)
            && packet == jpeg.data() && bytes && bytes <= jpeg.size(), "JPEG encode");
    if (timestamp) {
        require(bytes + 384 <= 104857600, "EXIF capacity");
        jpeg.resize(bytes + 384);
        packet = jpeg.data();
        auto tagged = iq4_jpeg_metadata_add_97(packet, uint32_t(bytes), uint32_t(jpeg.size()),
                                               timestamp, width, height);
        require(tagged > bytes && tagged <= jpeg.size(), "EXIF insertion");
        bytes = tagged;
    }
    Codec decoder(tj3Init(TJINIT_DECOMPRESS), tj3Destroy);
    require(decoder && !tj3DecompressHeader(decoder.get(), packet, bytes)
            && tj3Get(decoder.get(), TJPARAM_JPEGWIDTH) == width
            && tj3Get(decoder.get(), TJPARAM_JPEGHEIGHT) == height, "JPEG geometry");
    Bytes decoded(pixels.size());
    require(!tj3Decompress8(decoder.get(), packet, bytes, decoded.data(), 0, TJPF_RGB), "JPEG decode");
    write_output("pixels.rgb", pixels.data(), pixels.size());
    write_output("image.jpg", packet, bytes);
}
}

int main(int argc, char **argv) try {
    require(argc == 21, "use render.py");
    auto width = number(argv[2], 5660), height = number(argv[3], 5660);
    require(width && height && width * height <= IQ4_DOUBLE_MIX_MAX_PIXELS_74, "image size");
    const auto crop = resolve_crop(number(argv[4], 9), number(argv[5], 8));
    Iq4LutLease133 lut;
    lut.key = acquire_lut(argv[6], number(argv[7], 100));
    for (unsigned field = 0; field < 4; ++field)
        require(iq4_glow_set_142(field, number(argv[8 + field], 2)), "glow settings");
    auto grain_mode = number(argv[12], 7);
    require(iq4_grain_set_143(0, grain_mode & 3) && iq4_grain_set_143(1, grain_mode >> 2),
            "grain settings");
    const auto glow = iq4_glow_capture_142();
    const auto grain = iq4_grain_capture_143(number(argv[13]));
    auto pixels = read_input(argv[1], size_t(width) * height * 3);
    composite(pixels, width, height, argv[14], number(argv[15], 100));
    perspective(pixels, width, height, int(number(argv[18], 700)) - 350, number(argv[19], 250));
    if (number(argv[16], 1)) fit4k(pixels, width, height);
    if (crop) {
        Iq4JpegCrop112 plan{};
        require(iq4_jpeg_crop_plan_112(width, height, crop, &plan), "crop geometry");
        Bytes cropped(plan.bytes);
        require(iq4_jpeg_crop_rgb24_112(pixels.data(), pixels.size(), width, height, crop,
                                          cropped.data(), cropped.size(), &plan), "crop copy");
        pixels.swap(cropped);
        width = plan.width;
        height = plan.height;
    }
    auto data = pixels.data();
    const auto count = pixels.size();
    require(iq4_lut_rgb_133(lut.key, data, data, width, height, nullptr), "LUT processing");
    int glow_status = iq4_glow_rgb_142(glow, data, count, width * 3, data, count, width * 3,
                                       width, height, IQ4_GLOW_INTERPOLATED142, nullptr);
    require(glow_status == IQ4_GLOW_APPLIED142 || glow_status == IQ4_GLOW_SKIPPED142, "glow processing");
    int grain_status = iq4_grain_rgb_143(grain, data, count, width * 3, data, count, width * 3,
                                         width, height, nullptr);
    require(grain_status == IQ4_GRAIN_APPLIED143 || grain_status == IQ4_GRAIN_SKIPPED143, "grain processing");
    encode(pixels, int(width), int(height), int(number(argv[17], 100)), number(argv[20]));
    std::printf("%u %u %u %u %d %d %u\n", width, height, crop, unsigned(lut.key & 255),
                glow_status, grain_status, unsigned(grain >> 32));
    return 0;
} catch (const std::exception &error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
