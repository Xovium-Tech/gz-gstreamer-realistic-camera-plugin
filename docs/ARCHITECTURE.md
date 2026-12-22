# Camera and stream model

Gazebo Harmonic and Jetty build a separate `libGstRealisticCameraSystem.so` from the same C++17 sources. The world instance owns discovery, capture scheduling and rendering callbacks. A sensor entry provides settings. The adapter also recognizes sensor entries from the [upstream camera](https://github.com/Xovium-Tech/gz-gstreamer-enhanced-camera-plugin).

## Frame ownership and timing

```text
Gazebo camera → Camera::Copy → packed RGB image
     → SubmitFrame → one pending GstBuffer per camera
     → worker → optical effects → appsrc → queue → videoconvert
     → I420/x264 or NV12/NVENC → rtph264pay → udpsink
```

`PostUpdate` schedules each camera by simulation time. A single atomic publishes the request with its time. The render callback performs grouped `Render` and `PostRender` calls, copies the RGB image and samples the camera pose. It projects world gravity into the camera frame, measures forward speed and estimates angular velocity from consecutive rotations. Time reversal, a long gap or a large pose jump invalidates the corresponding motion estimate.

`SubmitFrame` copies the borrowed bytes into GStreamer-owned storage. Tightly packed row metadata accommodates camera widths that do not align to four bytes. When the latest frame replaces a pending frame, it replaces the motion sample too. Only the worker maps the buffer for processing. The clean bypass skips mapping unless local RGB capture is active. Camera effects run before either encoder. The plugin never changes the rendering camera or subscribes to an image topic.

The optional [RGB recorder](../README.md#record-rgb8-for-computer-vision) reads that same mapped buffer after processing, before `appsrc` takes ownership. It appends each manifest line after closing the corresponding RGB file. A capture can succeed during an encoder retry, so the manifest records worker output independently of network delivery. In local-only mode the worker skips pipeline construction and closes its input after reaching the frame limit or encountering a recording error.

Frame presentation timestamps follow the running GStreamer clock. Simulation time controls the effects, including pausing and replay. Each worker owns separate image scratch space, seed, water state and pipeline.

## Exposure and motion

The Gaussian point spread approximates soft focus. The worker samples the current view at one to seven instants along a shutter interval, depending on estimated travel. The readout time shifts each row's exposure interval. Each sample combines the estimated angular velocity of the real rendering camera, two bands of smooth seeded mount shake and a motor oscillator with a second harmonic. Inverse mapping uses bilinear interpolation and replicated edge pixels. Motion across the exposure is averaged in RGB.

This is a small-angle approximation to rotational optical flow. At rapid turns the model limits travel and sample count. It cannot infer depth, parallax or independently moving objects from one RGB frame.

## Wet cover

A plane perpendicular to the optical axis represents the protective window. The horizontal field of view and frame width give the focal length in pixels. With distance `d` from pupil to window, one pixel spans approximately `d / focal_px` millimetres on that plane. The simulated window extends by a pupil radius on each side.

**Water dynamics.** A seeded initial distribution supplies any residual wetting. The worker integrates at 60 simulation steps per second. It converts rainfall in mm/h into incoming volume using the window area and the ratio of normal closing speed to the assumed 5 m/s fall speed. Only positive closing speed adds water. No wind, shelter or evaporation is modeled. Deposits stick until the gravity load exceeds a contact-line threshold. Larger drops move down the projection of gravity, relax toward a terminal speed and leave smaller residual beads. Coalescence preserves volume at a fixed 50° contact angle. Excess spray above 512 active drops is discarded. The distribution, drag and retention constants are approximations.

Water state resets on camera recreation, backward time, a change in window dimensions or a jump of over two simulation seconds. A skipped frame within that bound advances the fixed steps with the latest measured pose and speed. Identical seeds reproduce the same initial conditions. Exact trajectories also depend on pose history.

**Optics.** The worker builds a bounded height field in window coordinates. It uses spherical caps for stationary beads and elongates moving ones. It refracts rays at the plane and at the water surface using Snell's law, with refractive index 1.333. The exit direction selects radiance from the current image. The visible scene bounds the lookup. Total internal reflection contributes no direct light. There are no drawn outlines, highlights or droplet textures.

An approximate linear-light conversion squares RGB values. For distant focus the worker integrates refracted radiance and fractional coverage across a circular pupil, then combines the result with unobstructed rays at full resolution. This approximation neglects secondary reflections, finite glass thickness and off-camera geometry. Its optical model follows the general treatment of refraction and defocus by [Hao et al.](https://openaccess.thecvf.com/content_ICCVW_2019/papers/PBDL/Hao_Learning_From_Synthetic_Photorealistic_Raindrop_for_Single_Image_Raindrop_Removal_ICCVW_2019_paper.pdf). It has no measured calibration for a specific lens.

## Recovery

One pending frame and leaky GStreamer queues bound latency under load. A resolution change recreates the encoder. A failure during NVENC startup or encoding disables it for that stream and selects x264. The worker polls warnings, errors and EOS even during a pause. Fatal errors and EOS trigger a one-second retry delay. A subsequent frame restarts streaming.

Removal stops the worker and retires the rendering camera on the render thread. A callback lifetime gate protects render teardown. `Stop()` rejects new submissions, clears the pending buffer, joins the worker and releases GStreamer state. It can run concurrently with `SubmitFrame` while the object remains alive.
