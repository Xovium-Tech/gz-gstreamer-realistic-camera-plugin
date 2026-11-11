#pragma once

#include <string>

namespace gst_plane_camera
{
std::string DefaultHost();
unsigned int SensorRate(double updateRate);

struct EffectConfig
{
  bool enabled{true};
  double blurSigmaPx{0.65};
  double exposureMs{4.0};
  double rollingShutterMs{8.0};
  double shakePx{2.0};
  double shakeHz{1.6};
  double vibrationPx{0.8};
  double vibrationHz{73.0};
  int rainDrops{0};
  double rainRateMmH{0};         // subsequent precipitation
  double rainRadiusMm{0.35};     // nominal contact radius
  double slideRadiusMm{0.65};    // adhesion threshold on vertical glass
  double coverDistanceMm{16};    // entrance pupil to protective window
  double apertureMm{1.4};        // entrance pupil diameter
  int seed{0};  // zero derives a stable seed from the camera name
};

// Parsed values only: no SDF or simulator types cross the adapter boundary.
struct StreamConfig
{
  std::string cameraName;
  std::string udpHost{DefaultHost()};
  int udpPort{5600};
  unsigned int rate{30};
  unsigned int bitrateKbps{16384};
  int x264SpeedPreset{1};
  bool useCuda{false};
  EffectConfig effects;
};

void NormalizeConfig(StreamConfig &config, const std::string &defaultCameraName);
} // namespace gst_plane_camera
