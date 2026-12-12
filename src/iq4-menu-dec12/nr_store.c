#include "../iq4-shooting-controls-v4/photo_choice.c"

static const char nr_name[] = "high-iso-nr.v1";

int iq4d_nr_read(struct fp_file_backend *storage, int *enabled) {
    unsigned char data[5];
    size_t length;
    int status = read_file(storage, storage->state_directory_fd, nr_name, data, sizeof(data), &length);
    if (status) return status;
    if (length == 3 && !memcmp(data, "on\n", 3)) *enabled = 1;
    else if (length == 4 && !memcmp(data, "off\n", 4)) *enabled = 0;
    else return fail(storage, EINVAL);
    return FP_OK;
}

int iq4d_nr_store(struct fp_file_backend *storage, int enabled) {
    int previous;
    int status = iq4d_nr_read(storage, &previous);
    if (status && status != FP_MISSING) return status;
    storage->durability_warning = 0;
    storage->last_write_committed = 0;
    const unsigned char *data = (const unsigned char *)(enabled ? "on\n" : "off\n");
    return atomic_replace(storage, storage->state_directory_fd, nr_name, data, enabled ? 3 : 4);
}
