# Gazebo GStreamer Realistic Camera Plugin

[![CI](https://github.com/Xovium-Tech/gz-gstreamer-realistic-camera-plugin/actions/workflows/build.yml/badge.svg?branch=main)](https://github.com/Xovium-Tech/gz-gstreamer-realistic-camera-plugin/actions/workflows/build.yml)
[![Latest release](https://img.shields.io/badge/release-v0.4.0-blue)](https://github.com/Xovium-Tech/gz-gstreamer-realistic-camera-plugin/releases/latest)

Stream Gazebo cameras over RTP/H.264 with optical blur, exposure during camera turns, mount shake, vibration, rolling shutter and water on the lens cover. Each camera has independent settings. Gazebo's own image topic stays clean.

[![Watch the decoded Jetty streams side by side](https://github.com/Xovium-Tech/gz-gstreamer-realistic-camera-plugin/raw/main/images/preview.gif)](https://github.com/Xovium-Tech/gz-gstreamer-realistic-camera-plugin/blob/main/images/approach.mp4)

The [10-second recording](https://github.com/Xovium-Tech/gz-gstreamer-realistic-camera-plugin/blob/main/images/approach.mp4) compares two cameras mounted together in Gazebo Jetty. The left stream bypasses processing. The right starts with a wet cover and flies through rain at 12 mm/h with a 5 ms exposure.

## Supported versions

| Target | Gazebo Sim | Rendering | Plugin | Tested OS |
| --- | --- | --- | --- | --- |
| `harmonic` | 8 | 8 | 2 | Ubuntu 24.04 |
| `jetty` | 10 | 10 | 4 | Ubuntu 24.04 |

Build one library per distribution. The plugin works with standalone Gazebo and PX4 SITL.

## Dependencies

Install [Harmonic](https://gazebosim.org/docs/harmonic/install_ubuntu/) or [Jetty](https://gazebosim.org/docs/jetty/install_ubuntu/) with Ogre2 and a working graphics driver. Then install the build and playback packages.

```bash
sudo apt update
sudo apt install -y build-essential cmake pkg-config libopencv-dev \
  libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev gstreamer1.0-tools \
  gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-bad \
  gstreamer1.0-plugins-ugly gstreamer1.0-libav
gst-inspect-1.0 x264enc
```

OpenCV 4 handles image processing on the CPU. Optional NVIDIA encoding requires a compatible driver and `gst-inspect-1.0 nvh264enc`. The build needs neither PX4 nor the CUDA SDK.

## Get the source and build

Clone with an account that can access this private repository.

```bash
git clone git@github.com:Xovium-Tech/gz-gstreamer-realistic-camera-plugin.git
cd gz-gstreamer-realistic-camera-plugin
```

Alternatively, extract the ZIP from the [latest release](https://github.com/Xovium-Tech/gz-gstreamer-realistic-camera-plugin/releases/latest) and open the extracted directory. The ZIP contains the source and build files. The Git checkout also includes the demo and tests.

```bash
distro=harmonic    # Set to jetty for Gazebo Sim 10
./build.sh "$distro"
export GZ_SIM_SYSTEM_PLUGIN_PATH="$PWD/build-$distro${GZ_SIM_SYSTEM_PLUGIN_PATH:+:$GZ_SIM_SYSTEM_PLUGIN_PATH}"
```

The result is `build-$distro/libGstRealisticCameraSystem.so`. Set `JOBS=4` to override the default of two build jobs. Use only one distribution's build directory in a given shell.

## Load and receive video

Load this world system once after the Sensors system. Keep your existing Sensors entry if the world already has one. On a PC with both distributions installed, use `gz-rendering8-ogre2` in the Harmonic Sensors entry to select the correct renderer.

```xml
<plugin filename="gz-sim-sensors-system" name="gz::sim::systems::Sensors">
  <render_engine>ogre2</render_engine>
</plugin>
<plugin filename="libGstRealisticCameraSystem.so" name="custom::GstRealisticCameraSystem"/>
```

Place a camera like this inside a model's `<link>`. Use an even width and height for H.264 and a unique camera name and UDP port for each stream.

```xml
<sensor name="camera_front" type="camera">
  <always_on>true</always_on>
  <update_rate>30</update_rate>
  <camera>
    <horizontal_fov>1.22</horizontal_fov>
    <image><width>1280</width><height>720</height><format>R8G8B8</format></image>
    <clip><near>0.05</near><far>6000</far></clip>
  </camera>
  <plugin filename="libGstRealisticCameraSystem.so" name="custom::GstRealisticCameraSystem">
    <udp_host>127.0.0.1</udp_host>
    <udp_port>5606</udp_port>
    <rate>30</rate>
    <bitrate_kbps>9500</bitrate_kbps>
    <use_cuda>false</use_cuda>
    <effects_enabled>true</effects_enabled>
    <blur_sigma_px>0.62</blur_sigma_px>
    <exposure_ms>5</exposure_ms>
    <rolling_shutter_ms>9</rolling_shutter_ms>
    <shake_px>3.2</shake_px>
    <shake_hz>1.8</shake_hz>
    <vibration_px>1.1</vibration_px>
    <vibration_hz>73</vibration_hz>
    <rain_drops>64</rain_drops>
    <rain_rate_mm_h>12</rain_rate_mm_h>
    <rain_radius_mm>0.43</rain_radius_mm>
    <cover_distance_mm>16</cover_distance_mm>
    <aperture_mm>1.4</aperture_mm>
    <effect_seed>13</effect_seed>
  </plugin>
</sensor>
```

Run the receiver in a separate terminal before starting the simulator.

```bash
gst-launch-1.0 udpsrc port=5606 \
  caps="application/x-rtp,media=video,clock-rate=90000,encoding-name=H264,payload=96" \
  ! rtph264depay ! h264parse ! avdec_h264 ! videoconvert ! autovideosink sync=false
```

### Try the two-camera approach

From the checkout, in the shell where you built the plugin, generate a self-contained world and start the server. It uses the configured simulator version even on a mixed installation. Open a second receiver on port `5604` for the clean reference. The rig crosses the threshold after about nine seconds. End the pass with Ctrl+C. Add `--static` to the Python command for a stationary comparison.

```bash
major=8
if [ "$distro" = jetty ]; then major=10; fi
python3 examples/airfield.py "$distro" > "build-$distro/airfield.sdf"
gz sim --force-version "$major" -s -r "$PWD/build-$distro/airfield.sdf"
```

### Repeat a flight at different light levels

The Git checkout includes a fixed airfield with emissive approach and runway lights.
Run the same motion and cameras with `--lighting day` (the default), `dusk` or
`night`. These presets adjust ambient and directional light, sky and fog color
in this example only. They are artistic lighting conditions. Real camera sensitivity,
automatic exposure and astronomical illumination require a separate calibration.

```bash
run_dir=$(mktemp -d)
python3 examples/airfield.py harmonic --lighting night --water-only > "$run_dir/night.sdf"
```

`--water-only` leaves rain on the wet camera and disables its additional defocus,
mount shake, vibration and shutter effects. Compare frames at matching capture times.
Keep the original settings by omitting the option. Use `--static` for a fixed rig.

### Share the camera effects with other engines

The same native effects used on the Gazebo worker can run on recorded RGB8
images from other renderers. Only C++17, CMake and OpenCV 4 core/imgproc
are required for this build from the repository root.

```bash
cmake -S . -B build-effects -DXOVIUM_EFFECTS_ONLY=ON
cmake --build build-effects -j2
ctest --test-dir build-effects --output-on-failure
```

Use `build-effects/libxovium_camera.so` with Xovium Installer's `tools/vision.py optics`
or directly through [the C API](include/xovium/camera.h). Allocate one handle per stream.
The offline layer supports independently selected Gaussian blur, mount shake and a
seeded initial droplet pattern. It assumes a fixed cover, zero additional precipitation
and no measured aircraft motion. Apply it to clean inputs. Avoid inadvertently
combining recorded effects with a second optical treatment.

### Record RGB8 for computer vision

This checkout can save the worker's RGB8 pixels after the configured effects and before H.264. Recording is off by default. From a Harmonic build shell, run a short local capture of both airfield cameras. Stop Gazebo with Ctrl+C after both cameras report `RGB capture complete`.

```bash
run_dir=$(mktemp -d)
echo "$run_dir"
python3 examples/airfield.py harmonic --lighting dusk > "$run_dir/airfield.sdf"
XOVIUM_RGB_DIR="$run_dir" XOVIUM_RGB_LIMIT=30 XOVIUM_RGB_ONLY=1 \
  gz sim --force-version 8 -s -r "$run_dir/airfield.sdf"
head -1 "$run_dir/wet-5606/frames.jsonl"
```

- `XOVIUM_RGB_DIR` selects an existing absolute directory. Each camera creates a fresh subdirectory, such as `wet-5606` or `clean-5604`. Existing streams are never overwritten or resumed. Use a fresh directory for each run.
- `XOVIUM_RGB_LIMIT` accepts 1–1000 frames per camera and defaults to 30. At 960 × 540 the example needs about 89 MiB for two cameras.
- `XOVIUM_RGB_ONLY=1` skips the encoder and UDP sink entirely, even after an error or the frame limit. Omit it to keep RTP alongside recording. Disk writes run on the camera worker. Slow storage can cause pending frames to be replaced, so match streams by capture time.

Each UTF-8 line in `frames.jsonl` describes a completed frame. `sensor_id` is the camera name, `capture_ns` is the integer simulation time of its scheduled capture, and `rgb` names a sibling file with exactly `width × height × 3` bytes in row-major RGB order. Metadata records the configured UDP port, effects flag and focal length in pixels when available. Delivery time is unknown. RTP presentation timestamps keep their usual clock. A file error or a simulation clock rewind stops that recording and prints a diagnostic.

### PX4 and existing models

In `src/modules/simulation/gz_bridge/server.config`, replace the previous camera streaming system with the following entry after Sensors. Start PX4 from the shell with the matching library path exported.

```xml
<plugin entity_name="*" entity_type="world"
        filename="libGstRealisticCameraSystem.so" name="custom::GstRealisticCameraSystem"/>
```

The new world system recognizes sensor settings from [GstPlaneCameraSystem](https://github.com/Xovium-Tech/gz-gstreamer-enhanced-camera-plugin). Update the sensor plugin name and filename too if the previous library is absent. Loading both world streamers would send duplicate video.

## Camera settings

All settings below belong in the sensor's `<plugin>`. Defaults give a dry camera with slight softness and motion. Set `<effects_enabled>false</effects_enabled>` to bypass processing before encoding.

| Parameter | Default | Effect |
| --- | ---: | --- |
| `blur_sigma_px` | 0.65 | Gaussian point spread in pixels, 0–6 |
| `exposure_ms` | 4 | Shutter interval for rotation, shake and vibration blur |
| `rolling_shutter_ms` | 8 | Top-to-bottom readout time. Zero gives a global shutter |
| `shake_px` / `shake_hz` | 2 / 1.6 | Irregular mount motion with roll. Amplitude 0–100 px, characteristic rate 0.1–20 Hz |
| `vibration_px` / `vibration_hz` | 0.8 / 73 | Motor oscillation with a second harmonic. Amplitude 0–30 px, frequency 1–500 Hz |
| `effect_seed` | 0 | Zero derives the seed from the camera name. Set the same positive seed for repeatable comparisons |

Exposure and readout each clamp to one frame period. Set either motion amplitude to zero to disable that source. A zero exposure keeps the instantaneous displacement without integrating motion.

### Water on the protective window

| Parameter | Default | Meaning |
| --- | ---: | --- |
| `rain_drops` | 0 | Initial deposits on the cover, 0–512, before merging |
| `rain_rate_mm_h` | 0 | Vertical precipitation in still air, 0–250 mm/h |
| `rain_radius_mm` | 0.35 | Contact radius scale for the size distribution, 0.05–2 mm |
| `slide_radius_mm` | 0.65 | Runoff threshold on a vertical cover at 1 g, 0.1–5 mm |
| `cover_distance_mm` | 16 | Distance from entrance pupil to cover, 3–150 mm |
| `aperture_mm` | 1.4 | Entrance pupil diameter, 0.1–10 mm. Estimate as focal length in mm divided by f-number |

Set both rain controls to zero for a dry cover. Use `rain_drops` alone for residual water after rain. A stationary vertical window in still air collects no new vertical rain. Flying forward or tilting the camera upward increases interception. The model assumes a mean fall speed of 5 m/s. Water can stick, merge, slide under projected gravity and leave small beads behind.

The plugin refracts scene light through the water and integrates it across the pupil. A larger aperture or closer window spreads a drop's influence over more pixels. For a particular camera, measure the cover spacing and use its actual field of view and aperture.

### Streaming

| Parameter | Default | Meaning |
| --- | --- | --- |
| `camera_name` | Sensor name | Rendering camera name or scoped name |
| `udp_host` | `PX4_VIDEO_HOST_IP` or `127.0.0.1` | An explicit host takes precedence |
| `udp_port` | 5600 | Destination port, 1–65535 |
| `rate` | Sensor rate or 30 | Stream cadence in simulation time, 1–240 FPS |
| `bitrate_kbps` | 16384 | Target bitrate, 64–200000 kbit/s |
| `use_cuda` | false | Try `nvh264enc` with per-camera x264 fallback |
| `x264_speed_preset` | 1 | Software preset, 1–10 |

## Tests

From a Git checkout, run the following in the build shell. The receiver test needs Python's GStreamer bindings and NumPy.

```bash
sudo apt install -y python3-gi gir1.2-gstreamer-1.0 python3-numpy
cmake -S . -B "build-$distro" -DBUILD_TESTING=ON -DGST_PLANE_CAMERA_RUNTIME_TESTS=ON
cmake --build "build-$distro" --parallel 2
ctest --test-dir "build-$distro" --output-on-failure
python3 tests/integration/compare_streams.py "$distro" "build-$distro"
python3 tests/integration/dynamic_cameras.py "$distro" "build-$distro"
```

See [testing](https://github.com/Xovium-Tech/gz-gstreamer-realistic-camera-plugin/blob/main/docs/TESTING.md) for NVENC verification, recording and test coverage.

## Limits

- The effects modify the encoded RGB view. They leave the simulated camera pose, other sensors and the Gazebo image topic unchanged.
- Shutter integration samples the current frame at up to seven offsets. It estimates camera rotation, with no depth-based parallax, independent object motion blur or newly visible geometry. High vibration frequencies can alias.
- The [wet-cover model](https://github.com/Xovium-Tech/gz-gstreamer-realistic-camera-plugin/blob/main/docs/ARCHITECTURE.md#wet-cover) approximates distant focus and uses the visible scene. It omits airborne streaks, wind, shelter and evaporation. Its physical parameters need calibration against a real camera for quantitative use.
- Each worker keeps only the newest pending frame. High resolutions, long exposures and multiple streams can lower delivered frame rates.

## License

[BSD 3-Clause](LICENSE), Copyright (c) 2026 Xovium Tech. Based on the [Enhanced Camera Plugin](https://github.com/Xovium-Tech/gz-gstreamer-enhanced-camera-plugin/tree/b8bf7bc75d1f4e5c0c21a725e1ca1b9811db6fbb). See [NOTICE](NOTICE) for retained PX4 attribution.
