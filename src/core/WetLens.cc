#include "WetLens.hh"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>

namespace gst_plane_camera
{
namespace
{
constexpr int maxDrops = 512;
constexpr float waterIndex = 1.333f;
constexpr float sinContact = 0.76604444f; // 50 degree contact angle
constexpr float cosContact = 0.64278761f;
constexpr double capVolume = 0.785565; // pi/6 * tan(25 deg) * (3 + tan(25 deg)^2)
constexpr float step = 1.f / 60.f;
float Cube(float value) { return value * value * value; }

// Approximate linear light by squaring RGB. The inverse transfer is applied
// once, after integrating clear and refracted rays across the entrance pupil.
cv::Vec3f Light(const cv::Vec3b &rgb)
{
  const cv::Vec3f p(rgb);
  return p.mul(p);
}

cv::Vec3f Radiance(const cv::Mat3b &scene, float x, float y)
{
  x = std::clamp(x, 0.f, scene.cols - 1.f);
  y = std::clamp(y, 0.f, scene.rows - 1.f);
  const int left = int(x), top = int(y);
  const int right = std::min(left + 1, scene.cols - 1);
  const int bottom = std::min(top + 1, scene.rows - 1);
  const float u = x - left, v = y - top;
  return (Light(scene(top, left)) * (1-u) + Light(scene(top, right)) * u) * (1-v)
       + (Light(scene(bottom, left)) * (1-u) + Light(scene(bottom, right)) * u) * v;
}
} // namespace

WetLens::WetLens(const EffectConfig &config, std::uint32_t _seed)
    : fx(config), seed(_seed), rng(seed)
{
  drops.reserve(maxDrops);
}

float WetLens::Radius()
{
  // More small beads than large ones. The same seed gives each camera a
  // repeatable series of impact positions and volumes.
  return fx.rainRadiusMm * (0.32f + 2.0f * Cube(std::generate_canonical<float, 24>(rng)));
}

void WetLens::Deposit(float radius)
{
  const float x = std::generate_canonical<float, 24>(rng) * window.width;
  const float y = std::generate_canonical<float, 24>(rng) * window.height;
  drops.push_back({{x, y}, {}, radius});
}

void WetLens::Coalesce()
{
  // At fixed contact angle, mass is proportional to the contact radius cubed.
  // A merged footprint can touch an already visited neighbour. Resolve the
  // whole chain now, including initial wetting on a stationary cover.
  std::size_t before;
  do {
    before = drops.size();
    for (std::size_t i = 0; i < drops.size(); ++i) {
      auto &a = drops[i];
      for (std::size_t j = i + 1; j < drops.size();) {
        const auto &b = drops[j];
        const auto delta = b.center - a.center;
        const float contact = a.radius + b.radius;
        if (delta.dot(delta) > contact * contact) {
          ++j;
          continue;
        }
        const float total = Cube(a.radius) + Cube(b.radius);
        const float fraction = Cube(b.radius) / total;
        a.center += delta * fraction;
        a.velocity += (b.velocity - a.velocity) * fraction;
        a.radius = std::cbrt(total);
        drops[j] = drops.back();
        drops.pop_back();
      }
    }
  } while (drops.size() < before);
}

void WetLens::Advance(const Capture &capture)
{
  // Integrate precipitation volume over the projected, exposed area. A dry
  // rear-facing window stays dry. The bounded model sheds excess spray.
  incoming += fx.rainRateMmH / 3600 * window.area() * step *
              std::max(0.0, capture.closingSpeed) / RainFallSpeed;
  while (incoming >= capVolume * Cube(nextRadius) && drops.size() < maxDrops) {
    incoming -= capVolume * Cube(nextRadius);
    Deposit(nextRadius);
    nextRadius = Radius();
  }
  if (drops.size() == maxDrops)
    incoming = 0;

  const cv::Point2f down(capture.gravityRight / 9.81, capture.gravityDown / 9.81);
  const float slope = cv::norm(down);
  const auto count = drops.size();
  for (std::size_t i = 0; i < count; ++i) {
    auto &drop = drops[i];
    // Gravitational loading scales with volume, contact-line pinning with
    // radius. Above the threshold, approximate viscous drag by relaxation.
    const float ratio = drop.radius / fx.slideRadiusMm;
    const float excess = std::max(0.f, slope * ratio * ratio - 1);
    const auto terminal = down * std::min(60.f, 4.f * excess);
    drop.velocity += (terminal - drop.velocity) * (step / 0.08f);
    drop.center += drop.velocity * step;
    // The receding contact line leaves small pinned beads on the glass.
    // Subtract their volume from the moving drop.
    const float speed = cv::norm(drop.velocity);
    drop.travel += speed * step;
    if (speed > 0.1f && drop.travel > drop.radius && drops.size() < maxDrops) {
      const float residual = std::min(0.18f, 0.22f * drop.radius);
      const auto tail = drop.center - drop.velocity * ((drop.radius + 1.2f * residual) / speed);
      drop.radius = std::cbrt(Cube(drop.radius) - Cube(residual));
      drop.travel = 0;
      drops.push_back({tail, {}, residual});
    }
  }
  drops.erase(std::remove_if(drops.begin(), drops.end(), [&](const Drop &d) {
    return d.center.x < -d.radius || d.center.y < -d.radius ||
           d.center.x > window.width + d.radius || d.center.y > window.height + d.radius;
  }), drops.end());
  Coalesce();
}

void WetLens::Surface(float pitch)
{
  height.setTo(0);
  for (const auto &d : drops) {
    const float speed = cv::norm(d.velocity);
    const cv::Point2f along = speed > 0.001f ? d.velocity / speed : cv::Point2f(0, 1);
    const float stretch = 1 + std::min(1.3f, 0.065f * speed);
    const float r = d.radius / pitch;
    const float cx = d.center.x / pitch - 0.5f, cy = d.center.y / pitch - 0.5f;
    const float range = stretch*r + 1;
    const int x0 = std::max(0, int(cx - range)), x1 = std::min(height.cols, int(cx + range + 1));
    const int y0 = std::max(0, int(cy - range)), y1 = std::min(height.rows, int(cy + range + 1));
    for (int y = y0; y < y1; ++y) {
      for (int x = x0; x < x1; ++x) {
        const cv::Point2f delta(x-cx, y-cy);
        const float u = delta.dot(along) / stretch;
        const float v = (delta.x*along.y - delta.y*along.x) * stretch;
        const float q = (u*u + v*v) / (r*r);
        if (q < 1) {
          const float h = r * (std::sqrt(1 - q*sinContact*sinContact) - cosContact) / sinContact;
          height(y, x) = std::max(height(y, x), h);
        }
      }
    }
  }
}

void WetLens::Trace(const cv::Mat &rgb, float focal, float pitch)
{
  const float scale = fx.coverDistanceMm / pitch;
  const float cx = (height.cols - 1)*0.5f, cy = (height.rows - 1)*0.5f;
  cv::resize(rgb, scene, {std::max(1, rgb.cols/3), std::max(1, rgb.rows/3)}, 0, 0, cv::INTER_AREA);
  const float fxScene = focal * scene.cols / rgb.cols, fyScene = focal * scene.rows / rgb.rows;
  rays.create(height.size());
  rays.setTo(0);
  cv::parallel_for_(cv::Range(1, height.rows-1), [&](const cv::Range &rows) {
    for (int y = rows.start; y < rows.end; ++y) {
      for (int x = 1; x < height.cols-1; ++x) {
        if (height(y,x) <= 0)
          continue;
        // A ray enters through the flat base. Parallel cover-glass interfaces
        // cancel in the thin-window approximation. Then refract out through
        // the water surface normal. Total internal reflection has no direct ray.
        const float dx = (x-cx) / scale, dy = (y-cy) / scale;
        const float inv = 1 / (waterIndex * std::sqrt(1 + dx*dx + dy*dy));
        const cv::Vec3f incident(dx*inv, dy*inv, std::sqrt(1 - (dx*dx + dy*dy)*inv*inv));
        cv::Vec3f normal((height(y,x-1) - height(y,x+1))*0.5f,
                         (height(y-1,x) - height(y+1,x))*0.5f, 1);
        normal *= 1.f / std::sqrt(normal.dot(normal));
        const float cosIn = incident.dot(normal);
        const float k = 1 - waterIndex*waterIndex*(1 - cosIn*cosIn);
        cv::Vec3f color(0, 0, 0);
        if (cosIn > 0 && k > 0) {
          const auto ray = incident*waterIndex + normal*(std::sqrt(k) - waterIndex*cosIn);
          if (ray[2] > 0.001f)
            color = Radiance(scene, (scene.cols-1)*0.5f + fxScene*ray[0]/ray[2],
                             (scene.rows-1)*0.5f + fyScene*ray[1]/ray[2]);
        }
        rays(y,x) = {color[0], color[1], color[2], 1};
      }
    }
  });
}

void WetLens::IntegratePupil(const cv::Rect &crop, float radius)
{
  // Focus at infinity. Integrate both irradiance and intercepted area over a
  // circular pupil. Horizontal prefix sums keep the cost linear in diameter.
  sums.create(rays.rows, rays.cols + 1);
  for (int y = 0; y < rays.rows; ++y) {
    auto *row = sums.ptr<cv::Vec4f>(y);
    row[0] = {};
    for (int x = 0; x < rays.cols; ++x)
      row[x+1] = row[x] + rays(y,x);
  }
  blurred.create(crop.size());
  blurred.setTo(0);
  int area = 0;
  for (int dy = -int(radius); dy <= int(radius); ++dy) {
    const int dx = int(std::sqrt(radius*radius - dy*dy));
    area += 2*dx + 1;
    const cv::Rect left(crop.x - dx, crop.y + dy, crop.width, crop.height);
    const cv::Rect right(crop.x + dx + 1, crop.y + dy, crop.width, crop.height);
    blurred += sums(right) - sums(left);
  }
  blurred *= 1.f / area;
}

void WetLens::Apply(cv::Mat rgb, const Capture &capture)
{
  const double focal = capture.focalPx > 0 ? capture.focalPx : rgb.cols / (2 * std::tan(0.5));
  const double mmPerPixel = fx.coverDistanceMm / focal;
  // Include the entrance pupil around the image so water just outside the
  // chief-ray footprint can still intercept part of an edge pixel's light.
  const cv::Size2f field(rgb.cols*mmPerPixel + fx.apertureMm,
                         rgb.rows*mmPerPixel + fx.apertureMm);
  using Ticks = std::chrono::duration<std::int64_t, std::ratio<1, 60>>;
  const auto elapsed = std::chrono::duration_cast<Ticks>(capture.simTime)
                       - std::chrono::duration_cast<Ticks>(previous);
  if (field != window || capture.simTime < previous || elapsed.count() > 120) {
    window = field;
    drops.clear();
    incoming = 0;
    rng.seed(seed);
    for (int i = 0; i < fx.rainDrops; ++i)
      Deposit(Radius());
    nextRadius = Radius();
    Coalesce();
  } else {
    for (auto i = 0; i < elapsed.count(); ++i)
      Advance(capture);
  }
  previous = capture.simTime;
  if (drops.empty())
    return;

  // Bound surface resolution and integrate the entrance pupil on this grid.
  const double pitch = std::max({mmPerPixel, fx.rainRadiusMm/6, fx.apertureMm/48,
                                  std::max(field.width, field.height)/512.0});
  const double radius = fx.apertureMm / (2 * pitch);
  const int pad = std::max(1, cvRound(radius));
  const cv::Rect crop(pad, pad, std::max(1, cvRound(rgb.cols*mmPerPixel/pitch)),
                                std::max(1, cvRound(rgb.rows*mmPerPixel/pitch)));
  height.create(crop.height + 2*pad, crop.width + 2*pad);
  Surface(pitch);
  Trace(rgb, focal, pitch);
  IntegratePupil(crop, radius);
  cv::resize(blurred, layer, rgb.size(), 0, 0, cv::INTER_LINEAR);
  cv::parallel_for_(cv::Range(0, rgb.rows), [&](const cv::Range &rows) {
    for (int y = rows.start; y < rows.end; ++y) {
      auto *pixels = rgb.ptr<cv::Vec3b>(y);
      const auto *wet = layer.ptr<cv::Vec4f>(y);
      for (int x = 0; x < rgb.cols; ++x) {
        if (wet[x][3] <= 0)
          continue;
        const auto dry = Light(pixels[x]) * std::max(0.f, 1 - wet[x][3]);
        for (int c = 0; c < 3; ++c)
          pixels[x][c] = cv::saturate_cast<uchar>(std::sqrt(dry[c] + wet[x][c]));
      }
    }
  });
}
} // namespace gst_plane_camera
