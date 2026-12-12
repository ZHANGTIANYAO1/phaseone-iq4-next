/* SPDX-License-Identifier: MIT */
#ifndef IQ4_EXPERIMENT_NCM16_H
#define IQ4_EXPERIMENT_NCM16_H

#include <stddef.h>
#include <stdint.h>

/* Deliberately narrow, explicitly negotiated profile, NOT a USB driver. */
#define NCM16_MAX_BLOCK 16384u
#define NCM16_MAX_FRAMES 32u
#define NCM16_MIN_FRAME 14u
#define NCM16_MAX_FRAME 1514u

struct ncm16_frame {
    const uint8_t *data;
    size_t length;
};

enum ncm16_result {
    NCM16_OK = 0,
    NCM16_ARGUMENT = -1,
    NCM16_TRUNCATED = -2,
    NCM16_FORMAT = -3,
    NCM16_RANGE = -4,
    NCM16_OVERLAP = -5,
    NCM16_CAPACITY = -6
};

/* Input frame buffers must not overlap dst. No allocation, I/O, or USB access.
 * Encode 1..32 Ethernet frames, NTB16, NDP16, no CRC, divisor/alignment 4.
 * used is zero on failure. seq is stored unchanged (wrap owned by caller). */
int ncm16_encode(uint8_t *dst, size_t capacity,
                 const struct ncm16_frame *frames, size_t count,
                 uint16_t seq, size_t *used);

/* Decode the same narrow profile. Chained NDPs are accepted. All validation
 * happens before publishing output frame views (which alias the input block).
 * USB trailing bytes beyond wBlockLength are permitted and excluded from views.
 * *count and *used are zero on failure. out needs NCM16_MAX_FRAMES slots.
 * This strict subset requires a 12-byte NTH, 4-byte aligned datagrams/tables,
 * 14..1514 byte Ethernet frames, no CRC and a maximum 16384-byte block. */
int ncm16_decode(const uint8_t *src, size_t received,
                 struct ncm16_frame out[NCM16_MAX_FRAMES],
                 size_t *count, size_t *used, uint16_t *seq);

#endif
