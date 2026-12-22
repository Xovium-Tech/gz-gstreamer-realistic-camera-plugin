#!/usr/bin/env python3
"""Write a self-contained two-camera approach to stdout. No model downloads."""
import argparse
import math
from pathlib import Path
import random
import xml.etree.ElementTree as ET


# Artistic lighting presets for this scene. Keep camera calibration and the
# emissive runway markers fixed when varying the environmental illumination.
LIGHTING = {
    "day": ("0.62 0.67 0.76", "0.53 0.66 0.77", "0.6 0.45 -0.65",
            "0.65 0.6 0.52", "0.16 0.17 0.2"),
    "dusk": ("0.13 0.14 0.22", "0.42 0.22 0.17", "0.88 0.45 -0.12",
             "0.43 0.19 0.075", "0.15 0.09 0.065"),
    "night": ("0.012 0.019 0.04", "0.005 0.009 0.026", "-0.42 0.52 -0.73",
              "0.035 0.052 0.09", "0.014 0.018 0.04"),
}


def paint(hex_rgb):
    return " ".join(f"{channel / 255:.4f}" for channel in bytes.fromhex(hex_rgb)) + " 1"


def scenery():
    visuals = []

    def shape(pos, size, color, angles="0 0 0", glow=False, kind="box"):
        dimensions = " ".join(map(str, size))
        tag = {"box": "size", "ellipsoid": "radii"}[kind]
        geometry = f"<{kind}><{tag}>{dimensions}</{tag}></{kind}>"
        tint = paint(color)
        light = f"<emissive>{tint}</emissive>" if glow else ""
        visuals.append(f"""
        <visual name="v{len(visuals)}">
          <pose>{' '.join(map(str, pos))} {angles}</pose>
          <geometry>{geometry}</geometry>
          <material><ambient>{tint}</ambient><diffuse>{tint}</diffuse>{light}</material>
        </visual>""")

    rng = random.Random(72)
    # Rainy hills behind a line of trees. Distant objects use cooler colors.
    shape((160, 0, -0.5), (1250, 1300, 1), "304125")
    for x, h, color in [(680, 99, "93acbd"), (510, 51, "627e8e"), (375, 22, "314957")]:
        # A layered silhouette with a low pass beyond the runway.
        points = ["<point>-600 -4</point>"]
        for y in range(-600, 601, 4):
            height = h * (0.65 + 0.62 * abs(math.sin(y / 161))
                          + 0.13 * math.sin(y / 35 + x) + 0.07 * math.sin(y / 12 + h)
                          + rng.uniform(-0.035, 0.035))
            points.append(f"<point>{y} {height:.2f}</point>")
        points.append("<point>600 -4</point>")
        visuals.append(f"""
        <visual name="ridge{x}">
          <pose>{x} 0 0 1.570796 0 1.570796</pose><cast_shadows>false</cast_shadows>
          <geometry><polyline>{''.join(points)}<height>1</height></polyline></geometry>
          <material><ambient>{paint(color)}</ambient><diffuse>{paint(color)}</diffuse></material>
        </visual>""")
    for _ in range(90):
        x, y = rng.uniform(0, 275), rng.choice([-1, 1]) * rng.uniform(70, 100)
        shape((x, y, 0), (4, 3, rng.uniform(5, 15)), rng.choice(["192a1d", "142721", "213c2f"]),
              kind="ellipsoid")

    # Runway threshold, edge lights, approach bars, taxiways and aiming points.
    shape((142, 0, 0), (284, 28, 0.1), "191d24")
    shape((66, 0, 0.01), (13, 135, 0.05), "252a30")
    shape((66, 0, 0.04), (0.25, 135, 0.01), "faaa10")
    shape((0.6, 0, 0.06), (0.7, 27, 0.02), "eceae2")
    for x in range(23, 280, 14):
        shape((x, 0, 0.06), (7, 0.42, 0.02), "dadbd0")
    for sign in (-1, 1):
        shape((142, sign*13.4, 0.06), (283, 0.25, 0.02), "dadbd0")
        shape((43, sign*6, 0.06), (15, 2.4, 0.02), "eceae2")
        for y in (2, 4, 6, 8, 10, 12):
            shape((7, sign*y, 0.06), (10, 1.15, 0.02), "eceae2")
            shape((-0.15, sign*y, 0.25), (0.2, 0.42, 0.22), "25ff77", glow=True)
        for x in range(4, 261, 9):
            shape((x, sign*14.2, 0.2), (0.28, 0.24, 0.28), "ffdc93", glow=True)
        for x in range(-62, 0, 10):
            shape((x, sign*6, 0.75), (0.14, 0.14, 1.5), "a34111")
            shape((x, sign*6, 1.6), (0.23, 1.4, 0.22), "ffbd52", glow=True)
    for i in range(4):
        shape((33, -18-i*1.6, 0.6), (0.5, 0.75, 0.5), "ff1510" if i < 2 else "fff4c2", glow=True)

    # Corrugated hangars with red trim and skylights, plus a glazed tower.
    for sign in (-1, 1):
        for x in (45, 93, 134, 174):
            y = sign * 47
            shape((x, y, 4.5), (28, 21, 9), "93968f")
            shape((x, y, 8.3), (28.2, 21.3, 0.75), "ae290d")
            shape((x, y - sign*10.6, 3.65), (23, 0.25, 7.3), "37414a")
            for s in (-1, 1):
                shape((x, y+s*5.5, 10), (29, 11.4, 0.35), "485460", f"{-s*0.18} 0 0")
            for k in range(-10, 11, 2):
                shape((x+k, y-sign*10.8, 5.3), (1.6, 0.15, 0.9), "90673e", glow=True)
            for k in range(-8, 9, 2):
                shape((x-14.04, y+k, 4.3), (0.12, 0.13, 8.6), "535e61")
    shape((23, 32, 9), (5, 5, 18), "b7b4a1")
    for z, w, h, color in [(16, 8, 1, "bf3813"), (17, 9.5, 1, "182630"),
                            (18.9, 8.5, 2.8, "153445"), (20.6, 10, 0.7, "e3dfce")]:
        shape((23, 32, z), (w, w, h), color)
    for i in range(-4, 5, 2):
        shape((18.7, 32+i, 18.9), (0.2, 0.15, 2.8), "16181b")
        shape((23+i, 27.7, 18.9), (0.15, 0.2, 2.8), "16181b")
    shape((23, 32, 23.5), (0.15, 0.15, 5.4), "233042")
    shape((23, 32, 26.3), (0.4, 0.4, 0.4), "ff1005", glow=True)
    for x, y in [(18, -29), (117, 26)]:
        for i in range(9):
            shape((x, y, i*1.4 + 0.7), (0.35, 0.35, 1.4), "dc3411" if i%2 == 0 else "eceae2")
        shape((x, y, 12.8), (0.3, 3.5, 0.25), "32373c")
        for i in (-1, 0, 1):
            shape((x, y+i, 13.2), (0.25, 0.85, 0.6), "ffe0a0", glow=True)
    return "".join(visuals)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("distro", choices=("harmonic", "jetty"))
    parser.add_argument("--static", action="store_true", help="Hold position for signal comparisons")
    parser.add_argument("--nvenc", action="store_true", help="Request hardware encoding on the wet camera")
    parser.add_argument("--lighting", choices=LIGHTING, default="day")
    parser.add_argument("--water-only", action="store_true",
                        help="Remove shake, blur and shutter effects for a paired water-only comparison")
    args = parser.parse_args()
    ambient, sky, direction, diffuse, specular = LIGHTING[args.lighting]
    base = ET.parse(Path(__file__).parent / args.distro / "world.sdf")
    plugins = "".join(ET.tostring(p, encoding="unicode") for p in base.findall("world/plugin"))
    cameras = base.findall(".//sensor")
    for camera, name, port in zip(cameras, ["wet", "clean"], [5606, 5604]):
        camera.set("name", name)
        camera.find("pose").text = "0 0 0 0 0.135 0"
        camera.find("camera/image/width").text = "960"
        camera.find("camera/image/height").text = "540"
        camera.find("camera/clip/far").text = "1000"
        camera.find("camera/horizontal_fov").text = "1.22"
        config = camera.find("plugin")
        config.find("camera_name").text = name
        config.find("udp_port").text = str(port)
        config.find("bitrate_kbps").text = "9500"
        config.find("rate").text = "30"
    wet = cameras[0].find("plugin")
    for tag, value in {"rain_drops": 64, "rain_radius_mm": 0.43, "shake_px": 3.2,
                       "vibration_px": 1.1, "blur_sigma_px": 0.62, "effect_seed": 13,
                       "use_cuda": str(args.nvenc).lower()}.items():
        wet.find(tag).text = str(value)
    if args.water_only:
        for tag in ("shake_px", "vibration_px", "blur_sigma_px", "exposure_ms", "rolling_shutter_ms"):
            wet.find(tag).text = "0"
    sensors = "".join(ET.tostring(sensor, encoding="unicode") for sensor in cameras)
    motion = "<static>true</static>" if args.static else """
      <plugin filename="gz-sim-velocity-control-system" name="gz::sim::systems::VelocityControl">
        <initial_linear>10 0 -0.82</initial_linear>
      </plugin>"""
    print(f"""<sdf version="1.9">
  <world name="airfield">
    <physics name="physics" type="ode"><max_step_size>0.002</max_step_size><real_time_factor>1</real_time_factor></physics>
    <scene>
      <ambient>{ambient} 1</ambient>
      <background>{sky} 1</background>
      <fog><type>linear</type><color>{sky} 1</color><start>45</start><end>610</end></fog>
    </scene>
    <light name="sun" type="directional">
      <cast_shadows>true</cast_shadows><direction>{direction}</direction>
      <diffuse>{diffuse} 1</diffuse><specular>{specular} 1</specular>
    </light>
    {plugins}
    <model name="runway"><static>true</static><link name="surface">{scenery()}
    </link></model>
    <model name="rig">
      <pose>{-44 if args.static else -93} 0 {10 if args.static else 14} 0 0 0</pose>
      {motion}
      <link name="mount">
        <gravity>false</gravity>
        {sensors}
      </link>
    </model>
  </world>
</sdf>""")


if __name__ == "__main__":
    main()
