#include "f4_h264_mp4_67/h264_mp4.h"
#include "f4_frame_write_66/vector.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 640, HEIGHT = 480, FILE_LIMIT = 16777216, PACKET_LIMIT = 1048576, MAX_FRAMES = 200 };
struct Output {
    uint8_t data[FILE_LIMIT];
    size_t length;
};
static struct Output output;
static uint8_t packet[PACKET_LIMIT];
static uint64_t stamps[MAX_FRAMES];

int iq4_f4_movie_frame66(struct Iq4Mkv *mux, const struct Iq4MoviePart66 parts[3],
                         enum Iq4MkvStatus *status) {
    (void)mux;
    (void)parts;
    (void)status;
    return 0;
}

static struct F3Io append(void *context, const uint8_t *bytes, uint32_t size) {
    struct Output *file = context;
    if (size > sizeof(file->data) - file->length) return (struct F3Io){F3_IO_FAIL, 0};
    memcpy(file->data + file->length, bytes, size);
    file->length += size;
    return (struct F3Io){F3_IO_DONE, size};
}

static struct F3Io patch(void *context, uint64_t offset, const uint8_t *bytes, uint32_t size) {
    struct Output *file = context;
    if (offset > file->length || size > file->length - offset) return (struct F3Io){F3_IO_FAIL, 0};
    memcpy(file->data + offset, bytes, size);
    return (struct F3Io){F3_IO_DONE, size};
}

static struct F3Io read_at(void *context, uint64_t offset, uint8_t *bytes, uint32_t size) {
    const struct Output *file = context;
    if (offset > file->length || size > file->length - offset) return (struct F3Io){F3_IO_FAIL, 0};
    memcpy(bytes, file->data + offset, size);
    return (struct F3Io){F3_IO_DONE, size};
}

static int complete(const struct Iq4Mkv *mux, const struct Iq4MkvReader *reader) {
    struct Iq4MkvScan scan = {0};
    if (iq4_mp4_validate_seal_67(mux, reader, output.length) != IQ4_MKV_SCAN_PACKET ||
        iq4_mkv_scan_begin(&scan, reader, output.length, WIDTH, HEIGHT, PACKET_LIMIT) != IQ4_MKV_SCAN_PACKET)
        return 0;
    uint32_t size = 0;
    uint64_t stamp = 0, sequence = 0;
    for (uint32_t index = 0; index < mux->frames; ++index) {
        if (iq4_mkv_scan_next(&scan, packet, sizeof(packet), &size, &stamp, &sequence) != IQ4_MKV_SCAN_PACKET ||
            stamp != stamps[index] || sequence != index + 1) return 0;
    }
    return iq4_mkv_scan_next(&scan, packet, sizeof(packet), &size, &stamp, &sequence) == IQ4_MKV_SCAN_END &&
           scan.frames == mux->frames && scan.offset == output.length && scan.ended;
}

static uint64_t integer(unsigned count) {
    uint64_t result = 0;
    while (count--) {
        int value = getchar();
        if (value == EOF) exit(2);
        result = (result << 8) | (unsigned)value;
    }
    return result;
}

static uint32_t block(uint32_t limit) {
    uint32_t size = (uint32_t)integer(4);
    if (!size || size > limit || fread(packet, 1, size, stdin) != size) exit(2);
    return size;
}

int main(void) {
    const uint32_t frames = (uint32_t)integer(4);
    if (frames == 0 || frames > MAX_FRAMES) return 2;
    struct Iq4Mkv mux = {0};
    const struct Iq4MkvIo io = {&output, append, patch};
    const struct Iq4MkvReader reader = {&output, read_at};
    if (iq4_mkv_begin(&mux, &io, WIDTH, HEIGHT, FILE_LIMIT, PACKET_LIMIT, frames) != IQ4_MKV_OK)
        return 3;
    uint32_t size = block(IQ4_H264_AVCC_LIMIT67);
    if (iq4_mkv_h264_config_67(&mux, packet, size) != IQ4_MKV_OK) return 4;
    for (uint32_t index = 0; index < frames; ++index) {
        stamps[index] = integer(8);
        size = block(PACKET_LIMIT);
        int status = iq4_mkv_packet(&mux, packet, size, stamps[index], index + 1);
        if (status != IQ4_MKV_OK) return status == IQ4_MKV_ORDER ? 5 : 6;
    }
    if (getchar() != EOF || ferror(stdin) || iq4_mkv_seal(&mux) != IQ4_MKV_OK || !output.length) return 7;
    output.data[output.length - 1] ^= 1;
    if (complete(&mux, &reader)) return 8;
    output.data[output.length - 1] ^= 1;
    if (!complete(&mux, &reader)) return 9;
    return fwrite(output.data, 1, output.length, stdout) == output.length && !fflush(stdout) ? 0 : 10;
}
