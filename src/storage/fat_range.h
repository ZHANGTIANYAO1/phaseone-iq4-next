#ifndef IQ4_FAT_RANGE89_H
#define IQ4_FAT_RANGE89_H
#include <stdint.h>
/* Caller owns a mounted, read-only partition and its media generation.
   The result may ONLY be used to schedule I/O. Keep stock statfs and capture gates. */
struct fat89_window { uint64_t begin, bytes; };
int fat89_range(const unsigned char sector[512],uint64_t partition_bytes,struct fat89_window *window);
#endif
