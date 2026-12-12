#ifndef SOURCE56_H
#define SOURCE56_H
#include "stream.h"
/* Optional adapter for seekable, previously decoded CFA16LE planes.
   Caller owns read-only descriptors, byte offsets, row pitches (samples)
   and reusable buffers. Supply exactly the same window to both sides. */
typedef struct {
    int fd;
    uint64_t offset;
    uint32_t stride;
    uint16_t *buffer;
    size_t samples;
} file56;
typedef struct {file56 side[2]; uint32_t rows;} files56;
/* Buffers must be independent of the descriptors, work area and output.
   Rechecks descriptor identity, size and write/change times before publish.
   Callers must ensure stable source and metadata across the entire call. */
int pair56_files(const files56 *files,uint32_t width,uint32_t height,
    uint32_t x,uint32_t y,uint32_t w,uint32_t h,const uint16_t clip[4],
    uint32_t neon,int32_t *scratch,size_t count,phase56 *result,size_t slots);
#endif
