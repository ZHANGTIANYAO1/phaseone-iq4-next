#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#endif
#define _XOPEN_SOURCE 700
#include "file_backend.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define NON_NCM (FP_ALL & ~FP_BIT(FP_USB_NCM))
_Static_assert(FP_COUNT == 4 && FP_USB_NCM == 0, "review new feature IDs before changing storage");
static const unsigned char magic[8] = {'I','Q','4','F','P','V','1',0};

/* The default is portable POSIX fstat. The saved IQ4 glibc2.28 exports
 * __fxstat(version0), while the newer build headers declare public fstat.
 * This explicit build-only adapter is verified against that saved library. */
#ifdef FP_FILE_LEGACY_GLIBC_STAT
#if !defined(__linux__) || !defined(__aarch64__)
#error legacy stat adapter only reviewed for AArch64 Linux
#endif
extern int __fxstat(int, int, struct stat *);
_Static_assert(sizeof(struct stat) == 128, "AArch64 stat ABI size changed");
_Static_assert(__builtin_offsetof(struct stat, st_mode) == 16 &&
               __builtin_offsetof(struct stat, st_size) == 48,
               "AArch64 stat fields used by backend changed");
#endif
static int file_stat(int fd, struct stat *s) {
#ifdef FP_FILE_LEGACY_GLIBC_STAT
    return __fxstat(0, fd, s);
#else
    return fstat(fd, s);
#endif
}

static int fail(struct fp_file_backend *b, int error) {
    b->last_errno = error;
    return FP_INVALID;
}
static uint32_t get32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void put32(unsigned char *p, uint32_t n) {
    for (unsigned i = 0; i < 4; ++i) p[i] = (unsigned char)(n >> (8u*i));
}
static uint32_t crc32(const unsigned char *p, size_t bytes) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < bytes; ++i) {
        crc ^= p[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}
static int injected(struct fp_file_backend *b, unsigned stage) {
#ifdef FP_FILE_TESTING
    if (b->test_fail_once == stage) {
        b->test_fail_once = 0;
        errno = EIO;
        return 1;
    }
#else
    (void)b; (void)stage;
#endif
    return 0;
}

static int split_canonical(const char *path, char *parent, char *leaf) {
    if (path == NULL || path[0] != '/') return 0;
    size_t n = strlen(path);
    if (n < 2 || n >= PATH_MAX || path[n-1] == '/' || strstr(path, "//") ||
        strstr(path, "/./") || strstr(path, "/../")) return 0;
    const char *last = strrchr(path, '/');
    if (!last || strcmp(last+1, ".") == 0 || strcmp(last+1, "..") == 0 ||
        strlen(last+1) >= FP_FILE_NAME_BYTES || strncmp(last+1, ".iq4fp-", 7) == 0) return 0;
    size_t parent_bytes = (size_t)(last - path);
    if (parent_bytes == 0) parent_bytes = 1;
    memcpy(parent, path, parent_bytes); parent[parent_bytes] = 0;
    char canonical[PATH_MAX];
    if (realpath(parent, canonical) == NULL || strcmp(canonical, parent) != 0) return 0;
    strcpy(leaf, last+1);
    return 1;
}
static int open_directory(const char *path) {
    int fd = open(path, O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    if (fd < 0) return -1;
    struct stat s;
    if (file_stat(fd, &s) != 0 || !S_ISDIR(s.st_mode)) {
        int error = errno ? errno : EINVAL;
        close(fd); errno = error; return -1;
    }
    return fd;
}

int fp_file_backend_open(struct fp_file_backend *b, const char *mode,
                         const char *state) {
    if (!b) return FP_INVALID;
    memset(b, 0, sizeof(*b));
    b->mode_directory_fd = b->state_directory_fd = -1;
    b->last_write_id = FP_COUNT;
    char mode_dir[PATH_MAX], state_dir[PATH_MAX];
    if (!split_canonical(mode, mode_dir, b->mode_name) ||
        !split_canonical(state, state_dir, b->state_name)) return fail(b, EINVAL);
    size_t prefix = strlen(mode_dir);
    if (strcmp(mode, state) == 0 || strcmp(mode_dir, state_dir) == 0 ||
        (strncmp(mode_dir, state_dir, prefix) == 0 &&
         (mode_dir[prefix-1] == '/' || state_dir[prefix] == '/')))
        return fail(b, EINVAL);
    b->mode_directory_fd = open_directory(mode_dir);
    if (b->mode_directory_fd < 0) return fail(b, errno);
    b->state_directory_fd = open_directory(state_dir);
    if (b->state_directory_fd < 0) {
        int error = errno;
        close(b->mode_directory_fd); b->mode_directory_fd = -1;
        return fail(b, error);
    }
    return FP_OK;
}
void fp_file_backend_close(struct fp_file_backend *b) {
    if (!b) return;
    if (b->mode_directory_fd >= 0) close(b->mode_directory_fd);
    if (b->state_directory_fd >= 0) close(b->state_directory_fd);
    b->mode_directory_fd = b->state_directory_fd = -1;
}

static int read_file(struct fp_file_backend *b, int directory, const char *name,
                      unsigned char *output, size_t capacity, size_t *bytes) {
    int fd = openat(directory, name, O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if (fd < 0) return errno == ENOENT ? FP_MISSING : fail(b, errno);
    struct stat s;
    if (file_stat(fd, &s) != 0 || !S_ISREG(s.st_mode) || s.st_size < 0 ||
        (uint64_t)s.st_size > capacity) {
        close(fd); return fail(b, EINVAL);
    }
    size_t used = 0;
    while (used < capacity) {
        ssize_t got = read(fd, output+used, capacity-used);
        if (got < 0) {
            if (errno == EINTR) continue;
            int error = errno; close(fd); return fail(b, error);
        }
        if (!got) break;
        used += (size_t)got;
    }
    if (close(fd) != 0) return fail(b, errno);
    *bytes = used;
    return FP_OK;
}
static int read_mode(struct fp_file_backend *b, int *value) {
    unsigned char data[7]; size_t bytes;
    int result = read_file(b, b->mode_directory_fd, b->mode_name, data, sizeof(data), &bytes);
    if (result) return result;
    if (bytes == 4 && memcmp(data, "ncm\n", 4) == 0) *value = 1;
    else if (bytes == 6 && memcmp(data, "stock\n", 6) == 0) *value = 0;
    else return fail(b, EINVAL);
    return FP_OK;
}
static int read_state(struct fp_file_backend *b, uint32_t *value) {
    unsigned char data[FP_FILE_STATE_BYTES+1]; size_t bytes;
    int result = read_file(b, b->state_directory_fd, b->state_name, data, sizeof(data), &bytes);
    if (result) return result;
    if (bytes != FP_FILE_STATE_BYTES || memcmp(data, magic, 8) != 0 ||
        get32(data+8) != 1 || get32(data+12) != NON_NCM ||
        (get32(data+16) & ~NON_NCM) != 0 || get32(data+20) != crc32(data,20))
        return fail(b, EINVAL);
    *value = get32(data+16);
    return FP_OK;
}
static int backend_read(void *opaque, unsigned id, int *value) {
    struct fp_file_backend *b = opaque;
    if (!b || !value || id >= FP_COUNT || b->mode_directory_fd < 0 ||
        b->state_directory_fd < 0) return FP_INVALID;
    if (id == FP_USB_NCM) return read_mode(b, value);
    uint32_t state;
    int result = read_state(b, &state);
    if (!result) *value = !!(state & FP_BIT(id));
    return result;
}

static int atomic_replace(struct fp_file_backend *b, int directory,
                           const char *name, const unsigned char *data, size_t bytes) {
    char temporary[96]; int fd = -1;
    if (injected(b, 1)) return fail(b, errno);
    for (unsigned attempt = 0; attempt < 8; ++attempt) {
        int n = snprintf(temporary, sizeof(temporary), ".iq4fp-%lu-%llu.tmp",
                         (unsigned long)getpid(), (unsigned long long)++b->temporary_sequence);
        if (n < 0 || (size_t)n >= sizeof(temporary)) return fail(b, EINVAL);
        fd = openat(directory, temporary, O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW, 0600);
        if (fd >= 0 || errno != EEXIST) break;
    }
    if (fd < 0) return fail(b, errno);
    size_t done = 0;
    int error = 0;
    if (injected(b, 2)) error = errno;
    while (!error && done < bytes) {
        ssize_t written = write(fd, data+done, bytes-done);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) { error = written < 0 ? errno : EIO; break; }
        done += (size_t)written;
    }
    if (!error && (injected(b, 3) || fsync(fd) != 0)) error = errno;
    if (close(fd) != 0 && !error) error = errno;
    if (!error && injected(b, 4)) error = errno;
    if (!error && renameat(directory, temporary, directory, name) != 0) error = errno;
    if (error) {
        unlinkat(directory, temporary, 0);
        return fail(b, error);
    }
    /* Irreversible visible commit boundary: no error return from here. The
     * core must update desired to match the renamed preference even if the
     * following durability barrier reports a warning. */
    b->last_write_committed = 1;
    if (injected(b, 5) || fsync(directory) != 0) {
        b->durability_warning = FP_FILE_WARN_DIRECTORY_SYNC;
        b->last_errno = errno;
    }
    return FP_OK;
}
static int backend_write(void *opaque, unsigned id, int value) {
    struct fp_file_backend *b = opaque;
    if (!b || id >= FP_COUNT || (value != 0 && value != 1) ||
        b->mode_directory_fd < 0 || b->state_directory_fd < 0) return FP_INVALID;
    b->durability_warning = 0; b->last_errno = 0;
    b->last_write_committed = 0; b->last_write_id = id;
    if (id == FP_USB_NCM) {
        int current;
        int result = read_mode(b, &current);
        if (result && result != FP_MISSING) return result;
        const unsigned char *data = (const unsigned char *)(value ? "ncm\n" : "stock\n");
        return atomic_replace(b, b->mode_directory_fd, b->mode_name, data, value ? 4 : 6);
    }
    uint32_t state;
    int result = read_state(b, &state);
    if (result == FP_MISSING) state = FP_DEFAULTS & NON_NCM;
    else if (result) return result;
    if (value) state |= FP_BIT(id); else state &= ~FP_BIT(id);
    unsigned char data[FP_FILE_STATE_BYTES];
    memcpy(data, magic, 8); put32(data+8, 1); put32(data+12, NON_NCM);
    put32(data+16, state); put32(data+20, crc32(data,20));
    return atomic_replace(b, b->state_directory_fd, b->state_name, data, sizeof(data));
}
struct fp_backend fp_file_backend_callbacks(struct fp_file_backend *b) {
    return (struct fp_backend){b, backend_read, backend_write};
}
unsigned fp_file_backend_warning(const struct fp_file_backend *b) {
    return b ? b->durability_warning : 0;
}
#ifdef FP_FILE_TESTING
void fp_file_backend_fail_once(struct fp_file_backend *b, unsigned stage) {
    if (b) b->test_fail_once = stage;
}
#endif
