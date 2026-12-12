#ifndef IQ4_EIS_MOTION_H
#define IQ4_EIS_MOTION_H
#include <stdint.h>

/* Offline motion-geometry prototype. Quaternions are w,x,y,z camera-to-world.
 * Rates are radians/second in calibrated camera axes. No sensor timestamps,
 * optical calibration, rolling-shutter model, allocation or device access.
 */
int em_integrate_body_rate(double camera_to_world[4],
                           const double camera_rate_rad_s[3], double dt_seconds);
int em_slerp(const double from[4], const double to[4], double fraction,
             double result[4]);

/* Destination-to-source pinhole transform:
 * H = K_source * R_source^T * R_virtual * inverse(K_virtual).
 * Virtual fx/fy are source fx/fy times zoom; principal point is unchanged.
 * Translation, lens distortion and exposure-time blur are not modeled.
 */
int em_inverse_homography(const double source_camera_to_world[4],
                          const double virtual_camera_to_world[4],
                          double fx, double fy, double cx, double cy,
                          double zoom, double result[9]);

/* All nine coefficients share one positive scale. An affine matrix uses the
 * canonical65536 scale when representable. Projective matrices use available
 * int32 range to preserve small bottom-row terms. The existing iw_warp_u8
 * ratio accepts either representation without changing its interface.
 */
int em_pack_homography(const double matrix[9], int32_t packed[9], double *scale);

/* Geometric crop search, with principal point inside the image. Corners of
 * the virtual image must map inside source bounds inset by margin_pixels.
 * Returns -2 if max_zoom cannot cover the frame; no optical/rolling model.
 */
int em_fit_zoom(const double source[4], const double target[4],
                double fx, double fy, double cx, double cy,
                uint32_t width, uint32_t height, double margin_pixels,
                double max_zoom, double *zoom);
#endif
