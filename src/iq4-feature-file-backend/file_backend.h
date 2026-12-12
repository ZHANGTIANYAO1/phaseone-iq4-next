#ifndef IQ4_FEATURE_FILE_BACKEND_H
#define IQ4_FEATURE_FILE_BACKEND_H

#include <stdint.h>
#include "../iq4-feature-policy/feature_policy.h"

#define FP_FILE_NAME_BYTES 256u
#define FP_FILE_STATE_BYTES 24u
#define FP_FILE_WARN_DIRECTORY_SYNC 1u

/* Calls for one backend, including diagnostics/close, must be serialized.
 * Parent directories must already exist and paths must be canonical absolute
 * paths. State must be outside the NCM payload directory. No directories are
 * created, and no service, network, process, App or boot action is performed. */
struct fp_file_backend {
    int mode_directory_fd, state_directory_fd;
    char mode_name[FP_FILE_NAME_BYTES], state_name[FP_FILE_NAME_BYTES];
    uint64_t temporary_sequence;
    unsigned durability_warning;
    int last_errno;
    int last_write_committed;
    unsigned last_write_id;
    unsigned test_fail_once;
};

/* Init does not create/read/write preference files. Existing corrupt files
 * are reported by read and are refused by write. Close only when callbacks
 * will no longer use this object. Call close on a successfully initialized
 * context before reinitializing it. */
int fp_file_backend_open(struct fp_file_backend *, const char *ncm_mode_path,
                         const char *state_path);
void fp_file_backend_close(struct fp_file_backend *);
struct fp_backend fp_file_backend_callbacks(struct fp_file_backend *);
unsigned fp_file_backend_warning(const struct fp_file_backend *);

#ifdef FP_FILE_TESTING
enum fp_file_test_stage {
    FP_FILE_TEST_BEFORE_TEMP = 1,
    FP_FILE_TEST_BEFORE_WRITE,
    FP_FILE_TEST_BEFORE_FILE_SYNC,
    FP_FILE_TEST_BEFORE_RENAME,
    FP_FILE_TEST_DIRECTORY_SYNC
};
void fp_file_backend_fail_once(struct fp_file_backend *, unsigned stage);
#endif

#endif
