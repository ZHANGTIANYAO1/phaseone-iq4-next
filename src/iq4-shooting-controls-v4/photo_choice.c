/* Compile in the legacy translation unit so both wire formats share the
 * same bounded reader, atomic replacement and durability reporting. */
#include "../iq4-feature-file-backend/file_backend.c"
#include "photo_choice.h"

static const char photo_choice_name[] = "photo-stabilization.v1";

int iq4_photo_choice_read(struct fp_file_backend *backend, int *enabled) {
    unsigned char data[5];
    size_t length;
    if (!backend || !enabled || backend->state_directory_fd < 0 ||
        strcmp(backend->state_name, photo_choice_name) == 0)
        return FP_INVALID;

    int result = read_file(backend, backend->state_directory_fd,
                           photo_choice_name, data, sizeof(data), &length);
    if (result != FP_OK)
        return result;
    if (length == 3 && memcmp(data, "on\n", 3) == 0)
        *enabled = 1;
    else if (length == 4 && memcmp(data, "off\n", 4) == 0)
        *enabled = 0;
    else
        return fail(backend, EINVAL);
    return FP_OK;
}

int iq4_photo_choice_write(struct fp_file_backend *backend, int enabled) {
    if (!backend || (enabled != 0 && enabled != 1))
        return FP_INVALID;

    backend->durability_warning = 0;
    backend->last_errno = 0;
    backend->last_write_committed = 0;
    backend->last_write_id = 4;

    int previous;
    int result = iq4_photo_choice_read(backend, &previous);
    if (result != FP_OK && result != FP_MISSING)
        return result;

    const unsigned char *bytes = (const unsigned char *)(enabled ? "on\n" : "off\n");
    return atomic_replace(backend, backend->state_directory_fd,
                          photo_choice_name, bytes, enabled ? 3 : 4);
}
