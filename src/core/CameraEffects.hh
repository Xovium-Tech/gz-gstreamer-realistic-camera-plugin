#pragma once

#include "gst_plane_camera/core/FrameView.hh"
#include "gst_plane_camera/core/StreamConfig.hh"

#include "WetLens.hh"

#include <opencv2/core.hpp>
#include <optional>

#include <cstdint>

namespace gst_plane_camera
{
// One instance per camera worker. Water persists on the cover while optical
// samples always come from the current frame.
class CameraEffects
{
public:
  explicit CameraEffects(const StreamConfig &config);
  void Apply(cv::Mat rgb, const Capture &capture);

private:
  cv::Vec3d Displacement(double seconds, double offset, const Capture &capture,
                         double radius) const;
  void Expose(cv::Mat rgb, const Capture &capture, double seconds);

  EffectConfig fx;
  std::uint32_t seed;
  cv::Mat source, coordinates, sample;
  std::optional<WetLens> water;
};
} // namespace gst_plane_camera
