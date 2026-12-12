#ifndef IQ4_PHOTO_CHOICE_H
#define IQ4_PHOTO_CHOICE_H

struct fp_file_backend;

/* Photo choice lives beside the existing state file. The menu owner
 * serializes calls on this backend. The capture owner reads a latched policy
 * value and does not share backend scratch or write preferences. */
int iq4_photo_choice_read(struct fp_file_backend *backend, int *enabled);
int iq4_photo_choice_write(struct fp_file_backend *backend, int enabled);

#endif
