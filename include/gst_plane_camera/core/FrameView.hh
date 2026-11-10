#pragma once

#include <chrono>
#include <cstddef>
#include <optional>

namespace gst_plane_camera
{
enum class PixelFormat { RGB8 };
inline constexpr double RainFallSpeed = 5.0; // assumed mean speed in still air, m/s

// Physical capture time is independent of the GStreamer presentation clock.
// Rates describe the motion of the scene in the image during a camera turn.
struct Capture
{
  std::chrono::nanoseconds simTime{};
  double horizontalPxPerSec{0};
  double verticalPxPerSec{0};
  double rollRadPerSec{0};
  double focalPx{0};
  // Gravity projected onto the cover (m/s²), and velocity along the
  // viewing direction relative to a vertical rain field (m/s).
  double gravityRight{0};
  double gravityDown{9.81};
  double closingSpeed{0};
};

// Borrowed, tightly packed RGB bytes, valid for the duration of SubmitFrame.
struct FrameView
{
  const void *data{nullptr};
  std::size_t size{0};
  unsigned int width{0};
  unsigned int height{0};
  unsigned int channels{3};
  PixelFormat format{PixelFormat::RGB8};
  // Optional pipeline running-time PTS. Unset preserves wall-clock appsrc
  // do-timestamp behavior; adapters must not insert simulator time by default.
  std::optional<std::chrono::nanoseconds> timestamp;
  Capture capture{};
};
} // namespace gst_plane_camera
