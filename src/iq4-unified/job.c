#include "job.h"
#include "noise/detail.h"
#include "jpeg_crop_112/settings.h"
#include "stock_storage_router_55/router.h"
#include <string.h>

int iq4u_capture(const struct iq4d *menu, uint64_t id, unsigned (*ratio)(void),
                 unsigned crop, unsigned format, unsigned sd_mode, unsigned present,
                 unsigned raw, struct iq4u_job *job) {
    if (!job) return -1;
    *job = (struct iq4u_job){0};
    struct iq4u_job next = {0};
    if (crop >= IQ4_JPEG_CROP_CHOICES112 ||
        !iq4_storage_plan_55(format,sd_mode,present,raw,&next.storage) ||
        !iq4d_capture(menu,id,ratio,&next.choice)) return -1;
    next.crop = crop == IQ4_JPEG_CROP_FOLLOW_MASK112 ? next.choice.ratio_mode : crop;
    if (format == IQ4_STORAGE_JPEG_ONLY_55) next.choice.token.captured_mask = 0;
    *job = next;
    return 0;
}

static int intersects(const void *first, size_t first_bytes, const void *second, size_t second_bytes) {
    uintptr_t left = (uintptr_t)first, right = (uintptr_t)second;
    return !left || !right || first_bytes > UINTPTR_MAX-left || second_bytes > UINTPTR_MAX-right ||
           (left < right+second_bytes && right < left+first_bytes);
}

int iq4u_tile(const struct iq4u_job *job, unsigned admitted, const uint16_t *source,
              uint16_t *output, const struct iq4u_noise *noise, const struct iq4u_motion *motion,
              void *scratch, size_t bytes) {
    if (!job || !job->choice.token.capture_id || !job->choice.token.session ||
        (admitted & ~(IQ4D_PHOTO | IQ4D_NR)) || (admitted & ~job->choice.token.captured_mask) ||
        (((uintptr_t)source | (uintptr_t)output) & 1) ||
        intersects(source, IQ4_PT_RAW_BYTES, output, IQ4_PT_RAW_BYTES)) return -1;
    const void *pixels = source;
    unsigned applied = 0;
    if ((admitted & IQ4D_PHOTO) && motion && motion->exposure_matched &&
        motion->capture_id == job->choice.token.capture_id) {
        if (intersects(output, IQ4_PT_RAW_BYTES, scratch, bytes)) return -1;
        iq4_pt_request request = {(const uint8_t *)source, IQ4_PT_RAW_BYTES, 1024, 0, 0,
                                  motion->count, motion->kernel, 0};
        iq4_pt_result result;
        int status = iq4_pt_run(&request, scratch, bytes, &result);
        if (status == IQ4_PT_FAULT) return -1;
        if (status == IQ4_PT_READY) {
            pixels = result.data;
            applied |= IQ4D_PHOTO;
        }
    }
    memcpy(output,pixels,IQ4_PT_RAW_BYTES);
    if ((admitted & IQ4D_NR) && noise) {
        if (iq4u_denoise(source,output,noise->black,noise->read_var,noise->slope,noise->white))
            return -1;
        applied |= IQ4D_NR;
    }
    return (int)applied;
}
