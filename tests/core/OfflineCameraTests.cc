#include "xovium/camera.h"
#include "CameraEffects.hh"

#include <iostream>
#include <limits>
#include <memory>
#include <vector>

#define CHECK(condition) do { if (!(condition)) { \
  std::cerr << __FILE__ << ':' << __LINE__ << ": " #condition "\n"; return 1; \
} } while (false)

int main()
{
  using namespace gst_plane_camera;
  using Camera = std::unique_ptr<XoviumCamera, decltype(&xovium_camera_destroy_v1)>;
  Camera camera(xovium_camera_create_v1(0.7, 1.5, 32, 3), xovium_camera_destroy_v1);
  CHECK(camera);
  CHECK(!xovium_camera_create_v1(-1, 0, 0, 3));
  CHECK(!xovium_camera_create_v1(std::numeric_limits<double>::quiet_NaN(), 0, 0, 3));
  CHECK(!xovium_camera_create_v1(0, 0, 513, 3));
  StreamConfig config;
  config.effects.seed = 3;
  config.effects.blurSigmaPx = 0.7;
  config.effects.shakePx = 1.5;
  config.effects.rainDrops = 32;
  config.effects.vibrationPx = 0;
  CameraEffects direct(config);
  std::vector<uint8_t> rgb(96 * 54 * 3);
  for (size_t i = 0; i < rgb.size(); ++i)
    rgb[i] = uint8_t(i * 29);
  auto apply = [&](int64_t time, double focal, size_t length) {
    return xovium_camera_apply_v1(camera.get(), rgb.data(), length, 96, 54, time, focal);
  };
  CHECK(apply(0, 0, rgb.size()) == 1);
  CHECK(apply(0, 65, rgb.size() - 1) == 1);
  for (int64_t time : {0, 33333333, 66666666}) {
    auto before = rgb, expected = rgb;
    Capture capture{};
    capture.focalPx = 65;
    capture.simTime = std::chrono::nanoseconds(time);
    direct.Apply(cv::Mat(54, 96, CV_8UC3, expected.data()), capture);
    CHECK(apply(time, 65, rgb.size()) == 0);
    CHECK(rgb != before && rgb == expected);
    CHECK(apply(time, 65, rgb.size()) == 1);
  }
  return 0;
}
