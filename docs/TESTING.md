# Verification

Use a Git checkout with the [build dependencies](../README.md#dependencies) and one build directory per Gazebo distribution. Use a display with a working Ogre2 driver or an EGL-capable installation without `DISPLAY`. The sample worlds contain no external models.

## Run locally

```bash
sudo apt install -y python3-gi gir1.2-gstreamer-1.0 python3-numpy
for distro in harmonic jetty; do
  cmake -S . -B "build-$distro" -DGZ_DISTRO="$distro" \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DGST_PLANE_CAMERA_RUNTIME_TESTS=ON
  cmake --build "build-$distro" --parallel 2
  ctest --test-dir "build-$distro" --output-on-failure
  python3 tests/integration/dynamic_cameras.py "$distro" "build-$distro"
  python3 tests/integration/compare_streams.py "$distro" "build-$distro"
done
```

To require hardware encoding of the wet stream, repeat the comparison with `--nvenc`. The test checks the actual encoder log and fails on fallback. To record an approach, use `--flight`. This option writes `clean.h264` and `wet.h264` in the build directory, replacing any previous test capture there. The raw elementary streams should be read at 30 frames/s.

```bash
python3 tests/integration/compare_streams.py jetty build-jetty --nvenc
python3 tests/integration/compare_streams.py jetty build-jetty --flight
ffmpeg -r 30 -i build-jetty/clean.h264 -r 30 -i build-jetty/wet.h264 \
  -filter_complex 'hstack=inputs=2:shortest=1' -frames:v 300 -c:v libx264 comparison.mp4
```

## What each test checks

| Test | Evidence |
| --- | --- |
| `core_config` | Stream defaults, bounds, environment precedence and sensor rate |
| `core_effects` | Blur and smear direction, row readout, motion timing, aperture, unlit frames, gravity, precipitation direction, skipping frames, seeds, clock rewind, resize and bypass |
| `core_rgb_capture` | Local-only worker output, exact post-effects and bypass bytes, integer nanoseconds above 2⁵³, row packing, limits, clock rewind and overwrite protection. Runs without sockets, encoders or a GPU. |
| `core_pipeline` | Real appsrc pixels, timestamps, strides, independent streams, packet headers, fallback, resolution changes, bus recovery and concurrent shutdown |
| `core_nvenc` | Hardware encoder initialization and submission at 640×360. Skips if unavailable |
| `cmake.backend_selection` | Distribution choice and rejection of a mixed CMake cache |
| `plugin.linkage` | Matching simulator, renderer and plugin ABI, with resolved libraries |
| `plugin.runtime` | 45 seconds in the simulator, two cameras reaching appsrc. May skip if the renderer is unavailable |
| `dynamic_cameras.py` | Removal, respawn, rejection of a monochrome stream, continued RGB delivery and clean shutdown |
| `compare_streams.py` | Two 960×540 local RTP streams decoded with GStreamer, nonblank images and a static matched-pose comparison of motion and sharpness |

The static comparison measures the median absolute frame-to-frame change and horizontal gradient energy of decoded luma after warm-up. It checks for temporal motion and loss of detail. It does not establish a match to a particular physical camera. The moving approach checks delivery and contrast because translating the rig also changes the reference image.

## Build the core alone

```bash
cmake -S . -B build-core -DGST_PLANE_CAMERA_BUILD_PLUGIN=OFF \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS="-Wall -Wextra -Wpedantic -Werror"
cmake --build build-core --parallel 2
ctest --test-dir build-core --output-on-failure
```

The [CI workflow](../.github/workflows/build.yml) runs a core build and separate Ubuntu 24.04 jobs for Harmonic and Jetty. It checks linkage, runs the rendering smoke test, stages an install and rebuilds an exported source tree. Read the CTest logs for skips. The Python lifecycle and receiver checks run separately on the test PC.
