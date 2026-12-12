#ifndef IQ4_DEC12_ADAPTER_H
#define IQ4_DEC12_ADAPTER_H

#include "../iq4-shooting-settings-01/settings.h"

enum {
    IQ4D_PREVIEW = FP_BIT(FP_PREVIEW_STABILIZATION),
    IQ4D_PHOTO = FP_BIT(FP_PHOTO_STABILIZATION),
    IQ4D_NR = 1u << 5,
    IQ4D_ALL = IQ4D_PREVIEW | IQ4D_PHOTO | IQ4D_NR,
    IQ4D_WRONG_THREAD = -101,
    IQ4D_EMPTY = -102
};

struct iq4d;
struct iq4d_state {
    uint32_t requested, admitted, read_errors;
    bool sync_warning;
};
struct iq4d_job {
    struct iq4_settings_capture token;
    unsigned ratio_mode;
};

int iq4d_open(struct iq4d **out, const char *mode_file, const char *features_file);
void iq4d_close(struct iq4d *menu);
struct iq4d_state iq4d_snapshot(const struct iq4d *menu);
int iq4d_submit(struct iq4d *menu, unsigned bit, int enabled);
int iq4d_drain(struct iq4d *menu);
int iq4d_result(struct iq4d *menu, int *store_result);
int iq4d_ready(struct iq4d *menu, uint32_t mask);
bool iq4d_capture(const struct iq4d *menu, uint64_t id, unsigned (*get_ratio)(void),
                  struct iq4d_job *job);
uint32_t iq4d_dispatch(const struct iq4d *menu, const struct iq4d_job *job, uint64_t id);

#endif
