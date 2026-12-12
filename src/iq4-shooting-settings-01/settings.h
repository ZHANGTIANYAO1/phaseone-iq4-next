#ifndef IQ4_STANDALONE_SETTINGS_H
#define IQ4_STANDALONE_SETTINGS_H

#include "../iq4-shooting-controls-v4/feature_policy.h"
#include <stdbool.h>

struct iq4_settings;
enum { IQ4_SETTINGS_BUSY = -100 };
/* This is a coherent by-value view, independent of the settings lifetime.
 * Requested/admitted never imply observed. Only known bits give meaning to
 * observed; other observed bits retain no status authority. */
struct iq4_settings_view {
    uint64_t session;
    uint32_t requested, ready, observed, known, pending, configurable, admitted, read_errors;
    bool durability_warning;
};
struct iq4_settings_capture { uint64_t session, capture_id; uint32_t captured_mask; };

/* Only caller-provided normal-file paths; parent directories already exist.
 * Configurable/ready are declarations by actual component owners. A saved
 * choice never installs a component or proves physical correction ability. */
int iq4_settings_open(struct iq4_settings **, const char *mode_path, const char *state_path,
    uint32_t configurable, uint32_t ready);
/* Stop all calls/readers before close. Previously copied views/tokens survive. */
void iq4_settings_close(struct iq4_settings *);
struct iq4_settings_view iq4_settings_snapshot(const struct iq4_settings *);
int iq4_settings_request(struct iq4_settings *, unsigned id, int desired);
int iq4_settings_ready(struct iq4_settings *, uint32_t ready);
int iq4_settings_observe(struct iq4_settings *, unsigned id, int observed);
int iq4_settings_forget(struct iq4_settings *, unsigned id);
/* One action per feature at a time. Callback runs outside the settings lock;
 * UI requests can persist while it runs. Success observes exactly the value
 * passed to callback, so a newer preference stays pending. Any action error
 * or owner/readiness invalidation makes observation unknown. */
int iq4_settings_apply(struct iq4_settings *, unsigned id, enum fp_stage,
    fp_apply_fn action, void *context);
bool iq4_settings_capture(struct iq4_settings_view, uint64_t capture_id,
    struct iq4_settings_capture *out);
/* Pure worker gate: immutable exposure snapshot AND current admitted photo
 * choice, in the same settings session. Preview never admits a photo job. */
uint32_t iq4_settings_worker_mask(struct iq4_settings_capture, struct iq4_settings_view current);

#ifdef IQ4_SETTINGS_TESTING
void iq4_settings_test_fail_store(struct iq4_settings *, unsigned stage);
#endif
#endif
