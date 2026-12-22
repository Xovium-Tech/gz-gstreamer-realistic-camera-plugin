#include "RgbRecorder.hh"

#include <glib.h>

#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <system_error>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace gst_plane_camera
{
namespace
{
void Check(int result, const char *operation)
{
  if (result < 0)
    throw std::system_error(errno, std::generic_category(), operation);
}

void Write(int fd, const void *bytes, std::size_t size)
{
  const auto *data = static_cast<const char *>(bytes);
  while (size) {
    const auto n = ::write(fd, data, size);
    if (n < 0 && errno == EINTR)
      continue;
    if (n <= 0)
      throw std::system_error(n ? errno : EIO, std::generic_category(), "write");
    data += n;
    size -= n;
  }
}

void Quote(std::ostream &out, const std::string &name)
{
  out << '"';
  for (unsigned char c : name) {
    if (c < 0x20)
      out << "\\u00" << std::hex << std::setfill('0') << std::setw(2) << int(c) << std::dec;
    else {
      if (c == '"' || c == '\\')
        out << '\\';
      out << c;
    }
  }
  out << '"';
}

constexpr int NewFile = O_WRONLY | O_CLOEXEC | O_CREAT | O_EXCL | O_NOFOLLOW;
} // namespace

RgbRecorder::RgbRecorder(const StreamConfig &cfg) : config(cfg)
{
  const char *root = std::getenv("XOVIUM_RGB_DIR");
  const char *only = std::getenv("XOVIUM_RGB_ONLY");
  localOnly = only && std::string_view(only) != "0";
  if (!localOnly && !root)
    return;

  try {
    if (localOnly && std::string_view(only) != "1")
      throw std::invalid_argument("XOVIUM_RGB_ONLY must be 0 or 1");
    if (!root || root[0] != '/')
      throw std::invalid_argument("XOVIUM_RGB_DIR must be an absolute path to a directory");
    unsigned int requested = 30;
    if (const char *value = std::getenv("XOVIUM_RGB_LIMIT")) {
      const auto end = value + std::string_view(value).size();
      const auto parsed = std::from_chars(value, end, requested);
      if (parsed.ec != std::errc{} || parsed.ptr != end || !requested || requested > 1000)
        throw std::invalid_argument("XOVIUM_RGB_LIMIT must be an integer in 1..1000");
    }
    if (cfg.cameraName.size() > 1024 || cfg.cameraName.find_first_not_of(' ') == std::string::npos ||
        !g_utf8_validate(cfg.cameraName.data(), cfg.cameraName.size(), nullptr))
      throw std::invalid_argument("expected a nonempty UTF-8 camera name up to 1024 bytes");
    for (unsigned char c : cfg.cameraName)
      if (c < 0x20)
        throw std::invalid_argument("camera name contains a control character");

    // Only the directory name is sanitized. Keep the original ID in JSON.
    auto label = cfg.cameraName.substr(0, 100);
    for (char &c : label)
      if (!g_ascii_isalnum(c) && c != '_' && c != '-')
        c = '_';
    const auto path = std::string(root) + "/" + label + "-" + std::to_string(cfg.udpPort);
    Check(::mkdir(path.c_str(), 0700), "create fresh camera directory");
    directory = ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    Check(directory, "open camera directory");
    manifest = ::openat(directory, "frames.jsonl", NewFile, 0600);
    Check(manifest, "create frames.jsonl");
    limit = requested;
    std::fprintf(stderr, "[GstRealisticCameraSystem] RGB capture %s (limit %u, %s)\n",
                 path.c_str(), limit, localOnly ? "local only" : "with RTP");
  } catch (const std::exception &error) {
    std::fprintf(stderr, "[GstRealisticCameraSystem] RGB capture disabled [%s]: %s\n",
                 cfg.cameraName.c_str(), error.what());
  }
}

RgbRecorder::~RgbRecorder()
{
  if (manifest >= 0)
    ::close(manifest);
  if (directory >= 0)
    ::close(directory);
}

void RgbRecorder::Record(const FrameView &frame)
{
  if (!Active())
    return;
  try {
    const auto time = frame.capture.simTime;
    if (time.count() < 0 || (lastTime && time <= *lastTime))
      throw std::invalid_argument("capture time must be nonnegative and strictly increasing");
    if (!frame.data || !frame.width || !frame.height || frame.channels != 3 ||
        frame.size > 256u * 1024u * 1024u ||
        frame.format != PixelFormat::RGB8 ||
        frame.width > std::numeric_limits<std::size_t>::max() / 3 / frame.height ||
        frame.size != std::size_t(frame.width) * 3 * frame.height)
      throw std::invalid_argument("expected tightly packed RGB8");

    char name[16];
    std::snprintf(name, sizeof(name), "%06u.rgb", count + 1);
    std::ostringstream json;
    json.imbue(std::locale::classic());
    json << "{\"sensor_id\":";
    Quote(json, config.cameraName);
    json << ",\"capture_ns\":" << time.count() << ",\"width\":" << frame.width
         << ",\"height\":" << frame.height << ",\"rgb\":\"" << name
         << "\",\"metadata\":{\"udp_port\":" << config.udpPort
         << ",\"effects_enabled\":" << std::boolalpha << config.effects.enabled;
    if (frame.capture.focalPx > 0 && std::isfinite(frame.capture.focalPx))
      json << ",\"focal_px\":" << std::setprecision(17) << frame.capture.focalPx;
    json << "}}\n";
    const auto line = json.str();

    // Publish the manifest entry after all RGB bytes have been closed. Never
    // reuse a file, even if another process places it inside this directory.
    const int fd = ::openat(directory, name, NewFile, 0600);
    Check(fd, "create RGB file");
    try {
      Write(fd, frame.data, frame.size);
    } catch (...) {
      ::close(fd);
      throw;
    }
    Check(::close(fd), "close RGB file");
    const auto offset = ::lseek(manifest, 0, SEEK_CUR);
    if (offset < 0)
      throw std::system_error(errno, std::generic_category(), "seek frames.jsonl");
    try {
      Write(manifest, line.data(), line.size());
    } catch (...) {
      Check(::ftruncate(manifest, offset), "roll back incomplete frames.jsonl entry");
      throw;
    }
    lastTime = time;
    if (++count == limit)
      std::fprintf(stderr, "[GstRealisticCameraSystem] RGB capture complete [%s] (%u frames)\n",
                   config.cameraName.c_str(), count);
  } catch (const std::exception &error) {
    limit = 0;
    std::fprintf(stderr, "[GstRealisticCameraSystem] RGB capture stopped [%s] after %u frames: %s\n",
                 config.cameraName.c_str(), count, error.what());
  }
}
} // namespace gst_plane_camera
