#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One stateful handle per camera stream. Supply increasing simulation times.
 * The offline preset models a static cover with initial droplets, Gaussian
 * defocus and optional mount shake. No implicit aircraft motion or weather.
 * Valid ranges: sigma 0..6 px, shake 0..100 px, drops 0..512, seed 1..INT32_MAX.
 * Null indicates creation failure. No ownership of caller buffers is retained. */
typedef struct XoviumCamera XoviumCamera;
XoviumCamera *xovium_camera_create_v1(double sigma_px, double shake_px, int drops, int seed);
/* In-place, contiguous RGB8. Supply focal length in pixels for a wet cover.
 * Returns 0 on success, 1 for invalid input and 2 for an internal failure.
 * Discard the camera and buffer on internal failure. */
int xovium_camera_apply_v1(XoviumCamera *camera, uint8_t *rgb, size_t bytes,
                           int width, int height, int64_t capture_ns, double focal_px);
void xovium_camera_destroy_v1(XoviumCamera *camera);

#ifdef __cplusplus
}
#endif
