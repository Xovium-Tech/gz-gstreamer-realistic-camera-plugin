#!/usr/bin/env python3
"""Receive the two real Gazebo cameras over RTP. Compare a static view or record a flyby."""
import argparse
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time
import uuid
import xml.etree.ElementTree as ET

import gi
import numpy as np

gi.require_version("Gst", "1.0")
from gi.repository import Gst


def receiver(recording):
    # Bind first, then supply the OS-selected port to the corresponding camera.
    tee = ("tee name=split split. ! queue ! filesink name=file sync=false async=false "
           "split. ! queue ! " if recording else "")
    pipe = Gst.parse_launch(
        'udpsrc name=udp address=127.0.0.1 port=0 buffer-size=2097152 '
        'caps="application/x-rtp,media=video,clock-rate=90000,encoding-name=H264,payload=96" '
        '! rtph264depay ! h264parse ! video/x-h264,stream-format=byte-stream,alignment=au ! '
        + tee + "avdec_h264 max-threads=2 ! videoconvert ! video/x-raw,format=GRAY8 "
        "! appsink name=frames sync=false max-buffers=4 drop=true")
    if recording:
        pipe.get_by_name("file").set_property("location", str(recording))
    if pipe.set_state(Gst.State.PLAYING) == Gst.StateChangeReturn.FAILURE:
        raise RuntimeError("could not start RTP receiver")
    return pipe


def collect(pipes, server, count, log, flight):
    previous = {}
    stats = {name: [] for name in pipes}
    deadline = time.monotonic() + 45
    while min(map(len, stats.values())) < count:
        if time.monotonic() > deadline or server.poll() is not None:
            raise RuntimeError(f"missing decoded frames, see {log}")
        for name, pipe in pipes.items():
            error = pipe.get_bus().pop_filtered(Gst.MessageType.ERROR)
            if error:
                raise RuntimeError(error.parse_error())
            sample = pipe.get_by_name("frames").emit("try-pull-sample", Gst.SECOND // 5)
            if not sample:
                continue
            caps = sample.get_caps().get_structure(0)
            assert (caps.get_value("width"), caps.get_value("height")) == (960, 540)
            buffer = sample.get_buffer()
            frame = np.frombuffer(buffer.extract_dup(0, buffer.get_size()), np.uint8)
            frame = frame.reshape(540, 960).astype(np.int16)
            if name in previous:
                change = np.abs(frame - previous[name]).mean()
                contrast = frame.std()
                edges = np.square(np.diff(frame.astype(np.float32), axis=1)).mean()
                stats[name].append((change, contrast, edges))
            previous[name] = frame
    for name in pipes:
        stats[name] = np.median(stats[name][5:], axis=0)
        change, contrast, edges = stats[name]
        print(f"{name}: {count + 1} decoded frames, median gray-level change {change:.3f}, "
              f"contrast {contrast:.2f}, horizontal gradient energy {edges:.2f}")
        assert contrast > 10, "blank or low-contrast stream"
    if not flight:
        # Same static scene and pose. The clean stream should remain still, with
        # sharper edges than the stream going through exposure and defocus.
        assert stats["wet"][0] > stats["clean"][0] + 0.3, "missing temporal effects"
        assert stats["wet"][2] < stats["clean"][2] * 0.9, "missing blur"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("distro", choices=("harmonic", "jetty"))
    parser.add_argument("build_dir", type=Path)
    parser.add_argument("--nvenc", action="store_true", help="Require NVENC on the wet stream")
    parser.add_argument("--flight", action="store_true", help="Save a moving approach as wet.h264 and clean.h264")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2]
    build = args.build_dir.resolve()
    generate = [sys.executable, root / "examples/airfield.py", args.distro]
    if not args.flight:
        generate.append("--static")
    if args.nvenc:
        generate.append("--nvenc")
    world = ET.fromstring(subprocess.check_output(generate))
    log = build / ("flight.log" if args.flight else "comparison.log")
    Gst.init(None)
    pipes = {}
    with tempfile.TemporaryDirectory(prefix="camera-compare-") as home, log.open("w") as output:
        server = None
        try:
            for sensor in world.findall(".//sensor"):
                name = sensor.attrib["name"]
                pipe = receiver(build / (name + ".h264") if args.flight else None)
                pipes[name] = pipe
                port = pipe.get_by_name("udp").get_property("port")
                assert port > 0
                sensor.find("plugin/udp_port").text = str(port)
            example = Path(home) / "comparison.sdf"
            ET.ElementTree(world).write(example)
            env = dict(os.environ, GZ_PARTITION="compare-" + uuid.uuid4().hex,
                       GZ_IP="127.0.0.1", GZ_HOMEDIR=home, GZ_SIM_SYSTEM_PLUGIN_PATH=str(build))
            major = "8" if args.distro == "harmonic" else "10"
            command = ["gz", "sim", "--force-version", major, "-s", "-r", "-v", "3", str(example)]
            if not env.get("DISPLAY"):
                command.append("--headless-rendering")
            server = subprocess.Popen(command, stdout=output, stderr=subprocess.STDOUT,
                                      env=env, start_new_session=True)
            collect(pipes, server, 300 if args.flight else 60, log, args.flight)
        finally:
            if server and server.poll() is None:
                os.killpg(server.pid, signal.SIGINT)
                try:
                    server.wait(timeout=15)
                except subprocess.TimeoutExpired:
                    os.killpg(server.pid, signal.SIGKILL)
                    server.wait()
            for pipe in pipes.values():
                pipe.set_state(Gst.State.NULL)
        assert server.returncode == 0, f"server shutdown failed, see {log}"
    logs = log.read_text(errors="replace")
    codec = "nvh264enc" if args.nvenc else "x264"
    assert f"using {codec} (effects on, rain drops 64)" in logs, f"wet stream settings, see {log}"
    assert "using x264 (effects off, rain drops 0)" in logs, f"clean stream settings, see {log}"
    assert "effects failed" not in logs and "GStreamer error" not in logs
    print(f"PASS {args.distro}: two independent 960x540 RTP/H.264 streams ({codec} and x264)")


if __name__ == "__main__":
    main()
