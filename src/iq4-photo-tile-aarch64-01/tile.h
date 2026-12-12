#ifndef IQ4_PHOTO_TILE_H
#define IQ4_PHOTO_TILE_H

#include <stddef.h>
#include <stdint.h>

#define IQ4_PT_SIDE 512u
#define IQ4_PT_RAW_BYTES (IQ4_PT_SIDE * IQ4_PT_SIDE * 2u)
#define IQ4_PT_MAX_TAPS 32u

enum iq4_pt_status {
    IQ4_PT_FAULT = -1,
    IQ4_PT_PASSTHROUGH = 0,
    IQ4_PT_READY = 1
};

enum iq4_pt_reason {
    IQ4_PT_PROCESSED = 0,
    IQ4_PT_IDENTITY = 1,
    IQ4_PT_WEAK_TEXTURE = 2
};

typedef struct iq4_pt_tap {
    int32_t dy, dx; /* Phase-plane pixels, each two sensor pixels. */
    double weight;
} iq4_pt_tap;

typedef struct iq4_pt_request {
    const uint8_t *source; /* Read-only owned u16 little-endian mosaic. */
    size_t source_bytes;
    uint32_t stride_bytes, sensor_x, sensor_y, tap_count;
    const iq4_pt_tap *taps;
    double sigma_floor;
} iq4_pt_request;

typedef struct iq4_pt_result {
    const uint8_t *data; /* READY only. Borrowed from caller's workspace. */
    size_t bytes;
    uint32_t stride_bytes, reason, clip_low, clip_high;
    double noise_sigma, texture_snr, regularization, peak_gain;
} iq4_pt_result;

size_t iq4_pt_workspace_bytes(void);
size_t iq4_pt_workspace_alignment(void);

/* All five objects (request, used source span, taps, workspace, result) must
 * be disjoint. The workspace must be caller-owned allocated storage, aligned
 * as reported above. The caller owns source validity for the entire call.
 *
 * FAULT leaves the result object untouched. PASSTHROUGH sets data=NULL and
 * bytes=0. In both cases the caller can use its original source. READY
 * publishes one complete packed mosaic. Its workspace must stay reserved
 * until all consumers finish. Workspace contents may change on any call.
 */
int iq4_pt_run(const iq4_pt_request *request, void *workspace,
               size_t workspace_bytes, iq4_pt_result *result);

#endif
