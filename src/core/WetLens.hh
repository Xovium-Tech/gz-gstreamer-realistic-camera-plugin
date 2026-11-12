#pragma once

#include "gst_plane_camera/core/FrameView.hh"
#include "gst_plane_camera/core/StreamConfig.hh"

#include <opencv2/core.hpp>

#include <cstdint>
#include <random>
#include <vector>

namespace gst_plane_camera
{
// Water on a flat protective window perpendicular to the optical axis.
// Positions, contact radii and velocities are in mm and mm/s on the window.
class WetLens
{
public:
  WetLens(const EffectConfig &config, std::uint32_t seed);
  void Apply(cv::Mat rgb, const Capture &capture);

private:
  struct Drop
  {
    cv::Point2f center;
    cv::Point2f velocity;
    float radius;
    float travel{0};
  };

  float Radius();
  void Deposit(float radius);
  void Coalesce();
  void Advance(const Capture &capture);
  void Surface(float pitch);
  void Trace(const cv::Mat &rgb, float focal, float pitch);
  void IntegratePupil(const cv::Rect &crop, float radius);

  EffectConfig fx;
  std::uint32_t seed;
  std::mt19937 rng;
  cv::Size2f window{};
  std::chrono::nanoseconds previous{};
  std::vector<Drop> drops;
  double incoming{0};
  float nextRadius{0};

  cv::Mat1f height;
  cv::Mat4f rays, sums, blurred, layer;
  cv::Mat3b scene;
};
} // namespace gst_plane_camera
