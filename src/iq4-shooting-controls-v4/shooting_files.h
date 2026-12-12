#ifndef IQ4_SHOOTING_FILES_V4_H
#define IQ4_SHOOTING_FILES_V4_H

#include "feature_policy.h"
#include "../iq4-feature-file-backend/file_backend.h"

struct shooting_files_v4 {
    struct fp_file_backend files;
    struct fp_backend legacy;
};

int shooting_files_v4_open(struct shooting_files_v4 *files, const char *mode,
                           const char *state);
void shooting_files_v4_close(struct shooting_files_v4 *files);
struct fp_backend shooting_files_v4_callbacks(struct shooting_files_v4 *files);

#endif
