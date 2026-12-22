#include "gst_plane_camera/core/StreamPipeline.hh"
#include "CameraEffects.hh"
#include "RgbRecorder.hh"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <thread>

#define CHECK(condition) do { if (!(condition)) { \
  std::cerr << __FILE__ << ':' << __LINE__ << ": " #condition "\n"; return 1; \
} } while (false)

namespace fs = std::filesystem;
using namespace gst_plane_camera;
using namespace std::chrono_literals;

namespace
{
std::string Read(const fs::path &path)
{
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

bool WaitFor(const fs::path &path, const std::string &expected)
{
  const auto timeout = std::chrono::steady_clock::now() + 5s;
  while (std::chrono::steady_clock::now() < timeout) {
    if (Read(path) == expected)
      return true;
    std::this_thread::sleep_for(5ms);
  }
  std::cerr << path << " produced " << Read(path) << "expected " << expected;
  return false;
}
} // namespace

int main(int argc, char **argv)
{
  // An optional *new* directory retains the two reference streams for external readers.
  fs::path root;
  if (argc == 2) {
    root = fs::absolute(argv[1]);
    CHECK(fs::create_directory(root));
  } else {
    auto temp = (fs::temp_directory_path() / "xovium-rgb-XXXXXX").string();
    CHECK(::mkdtemp(temp.data()));
    root = temp;
  }
  StreamConfig cfg;
  cfg.cameraName = "camera_front";
  cfg.udpPort = 5606;
  cfg.effects.rainDrops = 5;
  cfg.effects.seed = 13;
  unsetenv("XOVIUM_RGB_DIR");
  unsetenv("XOVIUM_RGB_ONLY");
  unsetenv("XOVIUM_RGB_LIMIT");
  CHECK(!RgbRecorder(cfg).Active());
  setenv("XOVIUM_RGB_DIR", root.c_str(), 1);
  for (const char *limit : {"", "0", "-1", "1.5", "2x", "1001", "9999999999999999999999"}) {
    setenv("XOVIUM_RGB_LIMIT", limit, 1);
    CHECK(!RgbRecorder(cfg).Active());
  }
  CHECK(fs::is_empty(root));
  setenv("XOVIUM_RGB_ONLY", "1", 1);
  setenv("XOVIUM_RGB_LIMIT", "2", 1);
  const auto dir = root / "camera_front-5606";
  const auto manifest = dir / "frames.jsonl";

  // Non-four-byte stride, non-grey channels and a time beyond exact double precision.
  cv::Mat chart(32, 63, CV_8UC3);
  for (int y = 0; y < chart.rows; ++y)
    for (int x = 0; x < chart.cols; ++x)
      chart.at<cv::Vec3b>(y, x) = {static_cast<unsigned char>(x % 3 ? 10 : 240),
                                   static_cast<unsigned char>(y * 7), 60};
  const std::string clean(reinterpret_cast<char *>(chart.data), chart.total() * 3);
  FrameView frame{chart.data, clean.size(), 63, 32, 3, PixelFormat::RGB8, 200ms};
  frame.capture.simTime = 9007199254740993ns;
  frame.capture.focalPx = 43.125;
  CameraEffects reference(cfg);
  StreamPipeline stream(cfg);
  std::string lines;
  for (const char *name : {"000001.rgb", "000002.rgb"}) {
    CHECK(stream.SubmitFrame(frame));
    auto expected = chart.clone();
    reference.Apply(expected, frame.capture);
    lines += "{\"sensor_id\":\"camera_front\",\"capture_ns\":" +
        std::to_string(frame.capture.simTime.count()) +
        ",\"width\":63,\"height\":32,\"rgb\":\"" + name +
        "\",\"metadata\":{\"udp_port\":5606,\"effects_enabled\":true,\"focal_px\":43.125}}\n";
    CHECK(WaitFor(manifest, lines));
    const auto recorded = Read(dir / name);
    CHECK(recorded != clean);
    CHECK(recorded == std::string(reinterpret_cast<char *>(expected.data), clean.size()));
    frame.capture.simTime += 33333333ns;
  }
  stream.SubmitFrame(frame);  // after the limit, no extra files or automatic RTP fallback
  stream.Stop();
  CHECK(!fs::exists(dir / "000003.rgb") && Read(manifest) == lines);
  CHECK(stream.Stats().pipelineStarts == 0 && stream.Stats().pushedFrames == 0);
  CHECK(stream.Stats().pipelineFailures == 0);
  CHECK(!RgbRecorder(cfg).Active());  // reusing a recording must fail
  CHECK(Read(manifest) == lines);

  cfg.cameraName = "camera_down";
  cfg.udpPort = 5604;
  cfg.effects.enabled = false;
  frame.capture = {};
  const auto down = root / "camera_down-5604";
  StreamPipeline bypass(cfg);
  CHECK(bypass.SubmitFrame(frame));
  CHECK(WaitFor(down / "frames.jsonl",
      "{\"sensor_id\":\"camera_down\",\"capture_ns\":0,\"width\":63,\"height\":32,"
      "\"rgb\":\"000001.rgb\",\"metadata\":{\"udp_port\":5604,\"effects_enabled\":false}}\n"));
  CHECK(Read(down / "000001.rgb") == clean);
  bypass.Stop();
  CHECK(bypass.Stats().pipelineStarts == 0);

  if (argc != 2) {
    cfg.cameraName = "line\nbreak";
    CHECK(!RgbRecorder(cfg).Active());
    cfg.cameraName = "../a\"b\\c?";
    RgbRecorder escaped(cfg);
    CHECK(escaped.Active());
    escaped.Record(frame);
    const auto safe = root / "___a_b_c_-5604";
    const auto first = Read(safe / "frames.jsonl");
    CHECK(first.find("\"sensor_id\":\"../a\\\"b\\\\c?\"") != std::string::npos);
    std::ofstream(safe / "000002.rgb") << "existing";
    frame.capture.simTime = 1ns;
    escaped.Record(frame);
    CHECK(!escaped.Active());
    CHECK(Read(safe / "000002.rgb") == "existing" && Read(safe / "frames.jsonl") == first);

    cfg.cameraName = "reset";
    RgbRecorder rewind(cfg);
    rewind.Record(frame);
    frame.capture.simTime = 0ns;
    rewind.Record(frame);
    CHECK(!rewind.Active() && !fs::exists(root / "reset-5604/000002.rgb"));
    fs::remove_all(root);
  }
  std::cout << "PASS: post-effects RGB8, clean bypass, simulation time, local-only limit and ownership\n";
}
