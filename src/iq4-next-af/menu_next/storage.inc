#include "adapter.h"
#include "../../iq4-feature-file-backend/file_backend.h"
/* The public capture adapter accepts mode indices 0 through 8. */
enum { IQ4N_RATIO_COUNT = 9 };
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

int iq4d_nr_read(struct fp_file_backend *storage, int *enabled);
int iq4d_nr_store(struct fp_file_backend *storage, int enabled);

enum { IDLE, SUBMITTED, WRITING, COMPLETE };
_Static_assert(ATOMIC_INT_LOCK_FREE == 2 && IQ4D_ALL < 256, "state layout");
struct iq4d {
    pthread_t ui;
    pthread_mutex_t writer;
    struct iq4_settings *settings;
    struct fp_file_backend nr;
    int nr_on, nr_invalid;
    uint64_t session;
    atomic_uint state, slot;
    unsigned bit;
    int enabled, result;
};

#include "availability.inc"
int iq4d_open(struct iq4d **out, const char *mode, const char *features) {
    if (!out || !mode || !features) return FP_INVALID;
    *out = NULL;
    const char *leaf = strrchr(features, '/');
    if (!leaf || strcmp(leaf + 1, "features.v1")) return FP_INVALID;
    struct iq4d *menu = calloc(1, sizeof(*menu));
    if (!menu) return FP_INVALID;
    if (pthread_mutex_init(&menu->writer, NULL)) {
        free(menu);
        return FP_INVALID;
    }
    int status = fp_file_backend_open(&menu->nr, mode, features);
    if (!status) {
        status = iq4_settings_open(&menu->settings, mode, features, FP_ALL, 0);
        if (status) fp_file_backend_close(&menu->nr);
    }
    if (status) {
        pthread_mutex_destroy(&menu->writer);
        free(menu);
        return status;
    }
    status = iq4d_nr_read(&menu->nr, &menu->nr_on);
    menu->nr_invalid = status != FP_OK && status != FP_MISSING;
    menu->ui = pthread_self();
    menu->session = iq4_settings_snapshot(menu->settings).session;
    atomic_init(&menu->state, 0);
    atomic_init(&menu->slot, IDLE);
    publish(menu);
    *out = menu;
    return FP_OK;
}

void iq4d_close(struct iq4d *menu) {
    if (!menu) return;
    iq4_settings_close(menu->settings);
    fp_file_backend_close(&menu->nr);
    pthread_mutex_destroy(&menu->writer);
    free(menu);
}

int iq4d_submit(struct iq4d *menu, unsigned bit, int enabled) {
    if (!menu || (bit != IQ4D_PREVIEW && bit != IQ4D_PHOTO && bit != IQ4D_NR && bit != IQ4N_SOUND_BIT && bit != 1u) ||
        (enabled != 0 && enabled != 1)) return FP_INVALID;
    if (!pthread_equal(menu->ui, pthread_self())) return IQ4D_WRONG_THREAD;
    if (atomic_load_explicit(&menu->slot, memory_order_acquire) != IDLE) return IQ4_SETTINGS_BUSY;
    if (iq4d_snapshot(menu).read_errors & bit) return FP_UNAVAILABLE;
    menu->bit = bit;
    menu->enabled = enabled;
    atomic_store_explicit(&menu->slot, SUBMITTED, memory_order_release);
    return FP_OK;
}

int iq4d_drain(struct iq4d *menu) {
    if (!menu) return FP_INVALID;
    if (pthread_equal(menu->ui, pthread_self())) return IQ4D_WRONG_THREAD;
    unsigned expected = SUBMITTED;
    if (!atomic_compare_exchange_strong_explicit(&menu->slot, &expected, WRITING,
            memory_order_acquire, memory_order_relaxed)) return IQ4D_EMPTY;
    pthread_mutex_lock(&menu->writer);
    if (menu->bit == IQ4D_NR) {
        menu->result = menu->enabled == menu->nr_on ? FP_OK : iq4d_nr_store(&menu->nr, menu->enabled);
        if (!menu->result) menu->nr_on = menu->enabled;
    } else {
        unsigned id = 0;
        /* Submit accepts only a single known nonzero bit. */
        for (unsigned bits = menu->bit; bits > 1; bits >>= 1) ++id;
        menu->result = iq4_settings_request(menu->settings, id, menu->enabled);
    }
    publish(menu);
    pthread_mutex_unlock(&menu->writer);
    atomic_store_explicit(&menu->slot, COMPLETE, memory_order_release);
    return FP_OK;
}

int iq4d_result(struct iq4d *menu, int *result) {
    if (!menu || !result) return FP_INVALID;
    if (!pthread_equal(menu->ui, pthread_self())) return IQ4D_WRONG_THREAD;
    if (atomic_load_explicit(&menu->slot, memory_order_acquire) != COMPLETE) return IQ4D_EMPTY;
    *result = menu->result;
    atomic_store_explicit(&menu->slot, IDLE, memory_order_release);
    return FP_OK;
}

bool iq4d_capture(const struct iq4d *menu, uint64_t id, unsigned (*get_ratio)(void),
                  struct iq4d_job *job) {
    if (!job) return false;
    *job = (struct iq4d_job){0};
    if (!menu || !id || !get_ratio) return false;
    unsigned ratio = get_ratio();
    if (ratio >= IQ4N_RATIO_COUNT) return false;
    struct iq4d_state state = iq4d_snapshot(menu);
    job->token = (struct iq4_settings_capture){menu->session, id, state.admitted & (IQ4D_PHOTO | IQ4D_NR)};
    job->ratio_mode = ratio;
    return true;
}

uint32_t iq4d_dispatch(const struct iq4d *menu, const struct iq4d_job *job, uint64_t id) {
    if (!menu || !job || !id || job->token.session != menu->session ||
        job->token.capture_id != id || job->ratio_mode >= IQ4N_RATIO_COUNT) return 0;
    struct iq4d_state state = iq4d_snapshot(menu);
    return job->token.captured_mask & state.admitted & (IQ4D_PHOTO | IQ4D_NR);
}
