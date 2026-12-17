/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef IQ4_RC76_BATCH_H
#define IQ4_RC76_BATCH_H

#include "clock.h"

enum { RC76_BATCHES=64, RC76_ROWS=32, RC76_ACCEL=32, RC76_GYRO=33 };
enum rc76_evidence {
    RC76_ATTEMPT=1,                    /* AP cache observed, no result implied */
    RC76_READ_OK=2, RC76_READ_FAILED=4, /* explicit return from the reader only */
    RC76_SENSOR_LOSS=8, RC76_CLIPPED=16, /* explicit sensor reports only */
    RC76_RX_GAP=32, RC76_RAIL=64,      /* inferred within a submitted group */
    RC76_CONFLICT=128                  /* incompatible receipts or payloads */
};

struct rc76_key {
    uint64_t session, ap_us; /* expanded AP microseconds at the FIFO read attempt */
    uint32_t source, ap_clock_id;
};
struct rc76_row {
    uint32_t receiver_id; /* log ID, NOT a sample sequence */
    int16_t x, y, z;
    uint16_t kind;        /* native 32 or 33 */
};
struct rc76_batch {
    uint64_t ap_us;
    uint32_t flags;
    uint16_t count, gyro;
    struct rc76_row rows[RC76_ROWS];
};
struct rc76_cache {
    uint64_t session;
    uint32_t ap_clock_id, used;
    uint64_t evicted, stale, oversized;
    struct rc76_batch group[RC76_BATCHES];
};

/* One zero-initialized cache per serialized receiver. Increasing sessions
 * invalidate all previous lookups. No callbacks, IO, allocation or blocking. */
#ifdef __cplusplus
extern "C" {
#endif
int rc76_begin(struct rc76_cache *,uint64_t session,uint32_t ap_clock_id);
/* Each nonempty offer is the complete observed group for this AP key, not
 * an incremental fragment. Replays are idempotent. RC64_OK means recorded
 * only; a timestamp alone cannot prove a read or identify an exposure. */
int rc76_offer(struct rc76_cache *,struct rc76_key,uint32_t flags,
               const struct rc76_row *,uint32_t count);
/* Borrowed until the next write. Only the first count rows are valid.
 * Retain the first payload on conflict, mark and exclude it from use. */
const struct rc76_batch *rc76_find(const struct rc76_cache *,struct rc76_key);
/* Diagnostic view of a single logged gyro. No path here supplies a hardware
 * sequence or time. RC66 will reject the RC64_AP_BATCH kind as intended. */
int rc76_gyro(const struct rc76_cache *,struct rc76_key,uint32_t index,
              struct rc66_tick *);
#ifdef __cplusplus
}
#endif
#endif
