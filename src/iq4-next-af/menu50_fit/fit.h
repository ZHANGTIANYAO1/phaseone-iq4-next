#ifndef MENU50_FIT_H
#define MENU50_FIT_H
#include <stdint.h>
enum { FIT50_EN=1, FIT50_ZH=2 };
enum { FIT50_INVALID=-1, FIT50_UNSAFE=0, FIT50_KEEP=1, FIT50_CHANGE_REQUIRED=2 };
enum { FIT50_TO32=1, FIT50_TO36=2, FIT50_TO48=4 };
/* All dimensions in physical pixels relative to the text rectangle origin.
 * icon_x is the nearest icon box edge, never its first opaque pixel.
 * smaller is the set of available smaller sizes, zero for fixed type.
 * face_sha is SHA256 of the actual face bytes. */
struct row50 {
    uint32_t wanted, px, smaller, width, height, icon_x, icon_y;
    uint8_t face_sha[32];
};
struct pick50 { uint32_t px, profile, qualified; };
int fit50(const struct row50 *row, struct pick50 *result);
#endif
