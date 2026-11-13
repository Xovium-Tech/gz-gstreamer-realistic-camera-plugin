#include "CameraEffects.hh"

#include <opencv2/imgproc.hpp>

#include <chrono>
#include <iostream>
#include <limits>

#define CHECK(condition) do { if (!(condition)) { \
  std::cerr << __FILE__ << ':' << __LINE__ << ": " #condition "\n"; return 1; \
} } while (false)

namespace
{
using namespace gst_plane_camera;
using namespace std::chrono_literals;

cv::Mat Apply(const StreamConfig &cfg, const cv::Mat &input, Capture capture = {})
{
  cv::Mat result = input.clone();
  CameraEffects(cfg).Apply(result, capture);
  return result;
}

double Sharpness(const cv::Mat &image)
{
  cv::Mat derivative;
  cv::Laplacian(image, derivative, CV_32F);
  return cv::norm(derivative, cv::NORM_L2SQR);
}

int ChangedPixels(const cv::Mat &a, const cv::Mat &b)
{
  cv::Mat delta;
  cv::absdiff(a, b, delta);
  cv::Mat gray;
  cv::cvtColor(delta, gray, cv::COLOR_RGB2GRAY);
  return cv::countNonZero(gray);
}
} // namespace

int main()
{
  // Exercise normalization at both ends, including values supplied outside SDF.
  StreamConfig cfg;
  cfg.rate = 240;
  auto &fx = cfg.effects;
  fx.blurSigmaPx = std::numeric_limits<double>::quiet_NaN();
  fx.rollingShutterMs = std::numeric_limits<double>::infinity();
  fx.exposureMs = 100;
  fx.shakePx = -10;
  fx.vibrationHz = 10000;
  fx.rainDrops = 100000;
  fx.rainRadiusMm = -1;
  fx.seed = -1;
  NormalizeConfig(cfg, "test");
  CHECK(fx.blurSigmaPx == EffectConfig{}.blurSigmaPx);
  CHECK(fx.exposureMs == 1000.0/240 && fx.rollingShutterMs == 1000.0/240);
  CHECK(fx.shakePx == 0 && fx.vibrationHz == 500 && fx.rainDrops == 512);
  CHECK(fx.rainRadiusMm == 0.05 && fx.seed == 0);

  // A high-contrast reference, with a non-aligned RGB row stride.
  cv::Mat chart(180, 318, CV_8UC3, cv::Scalar(40, 50, 60));
  for (int x = 10; x < chart.cols; x += 16)
    cv::rectangle(chart, {x, 0, 6, chart.rows}, {190, 230, 160}, cv::FILLED);
  for (int y = 16; y < chart.rows; y += 24)
    cv::line(chart, {0, y}, {chart.cols - 1, y}, {240, 90, 40}, 3);
  cfg = StreamConfig{};
  fx.enabled = false;
  fx.rainDrops = 36;
  CHECK(!ChangedPixels(chart, Apply(cfg, chart, {10s, 100, -500, 2})));
  fx.enabled = true;
  fx.blurSigmaPx = fx.shakePx = fx.vibrationPx = 0;
  fx.rollingShutterMs = fx.exposureMs = 0;
  fx.rainDrops = 0;
  CHECK(!ChangedPixels(chart, Apply(cfg, chart, {10s, 100, -500, 2})));
  fx.blurSigmaPx = 1.4;
  CHECK(Sharpness(Apply(cfg, chart)) < Sharpness(chart) * 0.1);
  fx.blurSigmaPx = 0;

  // Horizontal motion softens a vertical edge, but preserves a horizontal one.
  cv::Mat edge(120, 200, CV_8UC3, cv::Scalar::all(40));
  edge.colRange(100, 200).setTo(cv::Scalar::all(220));
  fx.exposureMs = 10;
  const auto moving = Apply(cfg, edge, {1s, 800, 0, 0});
  CHECK(Sharpness(moving) < Sharpness(edge) * 0.25);
  CHECK(!ChangedPixels(edge, Apply(cfg, edge, {1s, 0, 800, 0})));
  CHECK(!ChangedPixels(edge, Apply(cfg, edge)));
  fx.exposureMs = 0;
  fx.rollingShutterMs = 16;
  const auto readout = Apply(cfg, edge, {1s, 800, 0, 0});
  CHECK(readout.at<cv::Vec3b>(0, 99)[0] == 220);
  CHECK(readout.at<cv::Vec3b>(119, 100)[0] == 40);
  CHECK(ChangedPixels(chart, Apply(cfg, chart, {1s, 0, 0, 3})) > 2000);
  fx.rollingShutterMs = 0;

  fx.shakePx = 6;
  CHECK(ChangedPixels(Apply(cfg, chart, {1s}), Apply(cfg, chart, {2s})) > 10000);
  fx.shakePx = 0;
  fx.vibrationPx = 3;
  const auto instant = Apply(cfg, chart, {1s});
  CHECK(ChangedPixels(instant, Apply(cfg, chart, {1005ms})) > 5000);
  fx.rollingShutterMs = 12;
  CHECK(ChangedPixels(instant, Apply(cfg, chart, {1s})) > 5000);
  fx.exposureMs = 8;
  CHECK(Sharpness(Apply(cfg, chart, {1s})) < Sharpness(instant));
  double minimum = 0;
  cv::minMaxLoc(instant.reshape(1), &minimum);
  CHECK(minimum >= 40); // no black wedges at the image edges
}
