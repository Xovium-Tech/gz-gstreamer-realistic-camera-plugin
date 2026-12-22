#include "xovium/camera.h"

#include "CameraEffects.hh"
#include <cmath>

using namespace gst_plane_camera;

struct XoviumCamera
{
  explicit XoviumCamera(const StreamConfig &cfg)
    : effects(cfg), wet(cfg.effects.rainDrops > 0) {}
  CameraEffects effects;
  bool wet;
  int64_t previous{-1};
};

extern "C" XoviumCamera *xovium_camera_create_v1(double sigma, double shake, int drops, int seed)
{
  if (!std::isfinite(sigma) || sigma < 0 || sigma > 6 ||
      !std::isfinite(shake) || shake < 0 || shake > 100 ||
      drops < 0 || drops > 512 || seed <= 0)
    return nullptr;
  try {
    StreamConfig cfg;
    auto &fx = cfg.effects;
    fx.blurSigmaPx = sigma;
    fx.shakePx = shake;
    fx.vibrationPx = 0;
    fx.rainDrops = drops;
    fx.seed = seed;
    return new XoviumCamera(cfg);
  } catch (...) {
    return nullptr;
  }
}

extern "C" int xovium_camera_apply_v1(XoviumCamera *camera, uint8_t *rgb, size_t bytes,
                                      int width, int height, int64_t captureNs, double focal)
{
  if (!camera || !rgb || width < 1 || height < 1 || width >= 32767 || height >= 32767 ||
      bytes != size_t(width) * height * 3 || bytes > 256u * 1024u * 1024u ||
      captureNs <= camera->previous || !std::isfinite(focal) || focal < 0 ||
      (camera->wet && (focal < 1 || focal > 1e6)))
    return 1;
  try {
    Capture capture{};
    capture.simTime = std::chrono::nanoseconds(captureNs);
    capture.focalPx = focal;
    camera->effects.Apply(cv::Mat(height, width, CV_8UC3, rgb), capture);
    camera->previous = captureNs;
    return 0;
  } catch (...) {
    return 2;
  }
}

extern "C" void xovium_camera_destroy_v1(XoviumCamera *camera)
{
  delete camera;
}
