#pragma once

#include "gst_plane_camera/core/FrameView.hh"
#include "gst_plane_camera/core/StreamConfig.hh"

#include <optional>

namespace gst_plane_camera
{
// Owned exclusively by the camera worker. The manifest contains completed
// frames only. Both the limit and any recording error close this recording.
class RgbRecorder
{
public:
  explicit RgbRecorder(const StreamConfig &config);
  ~RgbRecorder();
  RgbRecorder(const RgbRecorder &) = delete;
  RgbRecorder &operator=(const RgbRecorder &) = delete;

  bool Active() const { return count < limit; }
  bool LocalOnly() const { return localOnly; }
  void Record(const FrameView &frame);

private:
  const StreamConfig &config;
  bool localOnly{false};
  unsigned int count{0};
  unsigned int limit{0};
  std::optional<std::chrono::nanoseconds> lastTime;
  int directory{-1};
  int manifest{-1};
};
} // namespace gst_plane_camera
