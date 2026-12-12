#include "shooting_files.h"
#include "photo_choice.h"

_Static_assert(FP_USB_NCM == 0 && FP_RESERVED_STARTUP == 1 &&
               FP_PREVIEW_STABILIZATION == 2 && FP_CAPTURE_SOUNDS == 3 &&
               FP_PHOTO_STABILIZATION == 4, "Persistent feature IDs changed");

static int read_choice(void *context, unsigned id, int *enabled) {
    struct shooting_files_v4 *files = context;
    if (!files || !enabled || id >= FP_COUNT)
        return FP_INVALID;
    if (id == FP_RESERVED_STARTUP)
        return FP_UNAVAILABLE;
    if (id == FP_PHOTO_STABILIZATION)
        return iq4_photo_choice_read(&files->files, enabled);
    if (!files->legacy.read)
        return FP_NO_BACKEND;
    return files->legacy.read(files->legacy.context, id, enabled);
}

static int write_choice(void *context, unsigned id, int enabled) {
    struct shooting_files_v4 *files = context;
    if (!files || id >= FP_COUNT || (enabled != 0 && enabled != 1))
        return FP_INVALID;
    if (id == FP_RESERVED_STARTUP)
        return FP_UNAVAILABLE;
    if (id == FP_PHOTO_STABILIZATION)
        return iq4_photo_choice_write(&files->files, enabled);
    if (!files->legacy.write)
        return FP_NO_BACKEND;
    return files->legacy.write(files->legacy.context, id, enabled);
}

int shooting_files_v4_open(struct shooting_files_v4 *files, const char *mode,
                           const char *state) {
    if (!files)
        return FP_INVALID;
    files->legacy = (struct fp_backend){0};
    int result = fp_file_backend_open(&files->files, mode, state);
    if (result == FP_OK)
        files->legacy = fp_file_backend_callbacks(&files->files);
    return result;
}

void shooting_files_v4_close(struct shooting_files_v4 *files) {
    if (!files)
        return;
    files->legacy = (struct fp_backend){0};
    fp_file_backend_close(&files->files);
}

struct fp_backend shooting_files_v4_callbacks(struct shooting_files_v4 *files) {
    return (struct fp_backend){files, read_choice, write_choice};
}
