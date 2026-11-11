#include "gst_plane_camera/core/StreamConfig.hh"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace gst_plane_camera
{
std::string DefaultHost()
{
  const char *host = std::getenv("PX4_VIDEO_HOST_IP");
  return host ? std::string(host) : std::string("127.0.0.1");
}

unsigned int SensorRate(double updateRate)
{
  if (!std::isfinite(updateRate) || updateRate <= 0.0)
    return 30;
  return static_cast<unsigned int>(std::lround(std::clamp(updateRate, 1.0, 240.0)));
}

void NormalizeConfig(StreamConfig &config, const std::string &defaultCameraName)
{
  if (config.cameraName.empty())
    config.cameraName = defaultCameraName;
  if (config.udpHost.empty())
    config.udpHost = DefaultHost();
  if (config.udpPort < 1 || config.udpPort > 65535) {
    std::cerr << "GstRealisticCameraSystem: invalid UDP port " << config.udpPort
              << " for [" << config.cameraName << "], using 5600\n";
    config.udpPort = 5600;
  }
  const auto requestedRate = config.rate;
  config.rate = std::clamp(config.rate, 1u, 240u);
  if (config.rate != requestedRate)
    std::cerr << "GstRealisticCameraSystem: rate " << requestedRate << " for ["
              << config.cameraName << "] is outside 1..240 FPS; using " << config.rate << '\n';
  const auto requestedBitrate = config.bitrateKbps;
  config.bitrateKbps = std::clamp(config.bitrateKbps, 64u, 200000u);
  if (config.bitrateKbps != requestedBitrate)
    std::cerr << "GstRealisticCameraSystem: bitrate " << requestedBitrate << " kbit/s for ["
              << config.cameraName << "] is outside 64..200000; using " << config.bitrateKbps << '\n';
  config.x264SpeedPreset = std::clamp(config.x264SpeedPreset, 1, 10);

  auto &fx = config.effects;
  const EffectConfig defaults;
  const auto limit = [&](const char *name, double &value, double fallback,
                         double low, double high) {
    const double safe = std::clamp(std::isfinite(value) ? value : fallback, low, high);
    if (safe != value)
      std::cerr << "GstRealisticCameraSystem: invalid " << name << " for ["
                << config.cameraName << "], using " << safe << '\n';
    value = safe;
  };
  limit("blur_sigma_px", fx.blurSigmaPx, defaults.blurSigmaPx, 0, 6);
  limit("exposure_ms", fx.exposureMs, defaults.exposureMs, 0, 1000.0 / config.rate);
  limit("rolling_shutter_ms", fx.rollingShutterMs, defaults.rollingShutterMs, 0, 1000.0 / config.rate);
  limit("shake_px", fx.shakePx, defaults.shakePx, 0, 100);
  limit("shake_hz", fx.shakeHz, defaults.shakeHz, 0.1, 20);
  limit("vibration_px", fx.vibrationPx, defaults.vibrationPx, 0, 30);
  limit("vibration_hz", fx.vibrationHz, defaults.vibrationHz, 1, 500);
  limit("rain_rate_mm_h", fx.rainRateMmH, defaults.rainRateMmH, 0, 250);
  limit("rain_radius_mm", fx.rainRadiusMm, defaults.rainRadiusMm, 0.05, 2);
  limit("slide_radius_mm", fx.slideRadiusMm, defaults.slideRadiusMm, 0.1, 5);
  limit("cover_distance_mm", fx.coverDistanceMm, defaults.coverDistanceMm, 3, 150);
  limit("aperture_mm", fx.apertureMm, defaults.apertureMm, 0.1, 10);
  fx.rainDrops = std::clamp(fx.rainDrops, 0, 512);
  fx.seed = std::max(0, fx.seed);
}
} // namespace gst_plane_camera
