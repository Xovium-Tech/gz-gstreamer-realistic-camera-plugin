#include "CameraEffects.hh"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>

namespace gst_plane_camera
{
namespace
{
constexpr double tau = 2 * CV_PI;

// Sample independent noise at a given lattice point, without advancing an RNG.
double Unit(std::uint32_t key)
{
  key ^= key >> 16;
  key *= 0x7feb352du;
  key ^= key >> 15;
  key *= 0x846ca68bu;
  key ^= key >> 16;
  return key / 4294967296.0;
}

double Smooth(double x)
{
  x = std::clamp(x, 0.0, 1.0);
  return x * x * (3 - 2 * x);
}

double Noise(double x, std::uint32_t key)
{
  const auto knot = std::floor(x);
  const auto index = key + static_cast<std::uint32_t>(static_cast<std::int64_t>(knot));
  const double a = Unit(index);
  return 2 * (a + Smooth(x - knot) * (Unit(index + 1) - a)) - 1;
}

} // namespace

CameraEffects::CameraEffects(const StreamConfig &config)
    : fx(config.effects), seed(fx.seed)
{
  if (!seed) {
    seed = 2166136261u;
    for (unsigned char c : config.cameraName)
      seed = (seed ^ c) * 16777619u;
  }
  if (fx.rainDrops || fx.rainRateMmH > 0)
    water.emplace(fx, seed);
}

cv::Vec3d CameraEffects::Displacement(double seconds, double offset,
                                     const Capture &capture, double radius) const
{
  // Approximate the camera's angular velocity as constant over the readout.
  // Limit travel near abrupt pose changes to avoid sampling far outside the image.
  const double limit = std::min(48.0, radius * 0.12);
  double x = std::clamp(offset * capture.horizontalPxPerSec, -limit, limit);
  double y = std::clamp(offset * capture.verticalPxPerSec, -limit, limit);
  double roll = std::clamp(offset * capture.rollRadPerSec, -0.06, 0.06);
  const double t = seconds + offset;
  if (fx.shakePx > 0) {
    // Smooth, irregular low-frequency motion plus a smaller, faster component.
    const double u = t * fx.shakeHz;
    x += fx.shakePx * (0.76 * Noise(u, seed) + 0.24 * Noise(2.7*u, seed + 731));
    y += fx.shakePx * (0.76 * Noise(1.13*u, seed + 101) + 0.24 * Noise(2.4*u, seed + 311));
    roll += 0.4 * fx.shakePx * Noise(0.83*u, seed + 571) / radius;
  }
  if (fx.vibrationPx > 0) {
    const double phase = tau * (fx.vibrationHz * t + Unit(seed + 47))
                         + 0.32 * std::sin(5.1*t);
    x += fx.vibrationPx * (0.8 * std::sin(phase) + 0.2 * std::sin(2*phase + 0.7));
    y += fx.vibrationPx * (0.7 * std::cos(phase) - 0.3 * std::cos(2*phase - 0.3));
  }
  return {x, y, roll};
}

void CameraEffects::Expose(cv::Mat rgb, const Capture &capture, double seconds)
{
  const double radius = 0.5 * std::hypot(rgb.cols, rgb.rows);
  const double shutter = fx.exposureMs * 0.001;
  const double readout = fx.rollingShutterMs * 0.001;
  const double speed = std::hypot(capture.horizontalPxPerSec, capture.verticalPxPerSec)
                       + radius * std::abs(capture.rollRadPerSec)
                       + fx.vibrationPx * tau * fx.vibrationHz
                       + fx.shakePx * 4 * fx.shakeHz;
  // Integrate up to seven points along the exposure path. A displacement below
  // a quarter pixel needs only the midpoint. No history or ghost frames.
  const double pairs = std::ceil((shutter * speed - 0.25) / 2);
  const int count = 1 + 2 * static_cast<int>(std::clamp(pairs, 0.0, 3.0));
  const double cx = (rgb.cols - 1) * 0.5, cy = (rgb.rows - 1) * 0.5;
  coordinates.create(rgb.size(), CV_32FC2);
  for (int i = 0; i < count; ++i) {
    const double mid = ((i + 0.5) / count - 0.5) * shutter;
    cv::parallel_for_(cv::Range(0, rgb.rows), [&](const cv::Range &rows) {
      for (int row = rows.start; row < rows.end; ++row) {
        const double offset = mid + (row - cy) * readout / rgb.rows;
        const auto d = Displacement(seconds, offset, capture, radius);
        // Inverse map about the principal point, evaluated at this scan line's time.
        const float cosine = std::cos(d[2]), sine = std::sin(d[2]);
        const float x0 = cx - cosine * (cx + d[0]) + sine * (row - cy - d[1]);
        const float y0 = cy + sine * (cx + d[0]) + cosine * (row - cy - d[1]);
        auto *map = coordinates.ptr<cv::Vec2f>(row);
        for (int col = 0; col < rgb.cols; ++col)
          map[col] = {x0 + col*cosine, y0 - col*sine};
      }
    });
    cv::Mat &out = i == 0 ? rgb : sample;
    cv::remap(source, out, coordinates, cv::noArray(), cv::INTER_LINEAR, cv::BORDER_REPLICATE);
    if (i > 0)
      cv::addWeighted(rgb, i / (i + 1.0), sample, 1.0 / (i + 1.0), 0, rgb);
  }
}

void CameraEffects::Apply(cv::Mat rgb, const Capture &capture)
{
  if (!fx.enabled)
    return;
  const double seconds = std::chrono::duration<double>(capture.simTime).count();
  const bool moving = fx.shakePx > 0 || fx.vibrationPx > 0 ||
      ((fx.exposureMs > 0 || fx.rollingShutterMs > 0) &&
       (capture.horizontalPxPerSec || capture.verticalPxPerSec || capture.rollRadPerSec));
  if (fx.blurSigmaPx > 0)
    cv::GaussianBlur(rgb, moving ? source : rgb, {}, fx.blurSigmaPx);
  else if (moving)
    rgb.copyTo(source);
  if (moving)
    Expose(rgb, capture, seconds);
  if (water)
    water->Apply(rgb, capture);
}
} // namespace gst_plane_camera
