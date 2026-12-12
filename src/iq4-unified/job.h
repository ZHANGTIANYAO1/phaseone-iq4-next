#ifndef IQ4U_JOB_H
#define IQ4U_JOB_H
#include "../iq4-menu-dec12/adapter.h"
#include "../iq4-photo-tile-aarch64-01/tile.h"
#include "stock_storage_router_55/plan.h"

struct iq4u_job {
    struct iq4d_job choice;
    struct Iq4StoragePlan55 storage;
    uint32_t crop;
};
struct iq4u_noise {
    float black, read_var, slope;
    unsigned white;
};
struct iq4u_motion {
    uint64_t capture_id;
    const iq4_pt_tap *kernel;
    unsigned count;
    bool exposure_matched;
};
int iq4u_capture(const struct iq4d *menu, uint64_t id, unsigned (*ratio)(void),
                 unsigned crop, unsigned format, unsigned sd_mode, unsigned present,
                 unsigned raw, struct iq4u_job *job);
int iq4u_tile(const struct iq4u_job *job, unsigned admitted, const uint16_t *source,
              uint16_t *output, const struct iq4u_noise *noise, const struct iq4u_motion *motion,
              void *scratch, size_t bytes);
#endif
