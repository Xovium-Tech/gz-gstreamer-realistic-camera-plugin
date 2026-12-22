"""Generate the actual fixtures without a simulator, GPU or network."""
from pathlib import Path
import subprocess
import sys
import unittest
import xml.etree.ElementTree as ET


SCRIPT = Path(__file__).resolve().parents[1] / "examples/airfield.py"


def generate(distro, *options):
    return subprocess.check_output([sys.executable, "-B", SCRIPT, distro, *options])


class Lighting(unittest.TestCase):
    def test_only_illumination_changes(self):
        for distro in ("harmonic", "jetty"):
            with self.subTest(distro=distro):
                baseline = generate(distro)
                self.assertEqual(baseline, generate(distro, "--lighting", "day"))
                reference = ET.fromstring(baseline)
                ambient = []
                for preset in ("day", "dusk", "night"):
                    root = ET.fromstring(generate(distro, "--lighting", preset))
                    self.assertEqual([ET.tostring(m) for m in root.findall(".//model")],
                                     [ET.tostring(m) for m in reference.findall(".//model")])
                    self.assertGreater(len(root.findall(".//emissive")), 60)
                    sky = root.findtext(".//background")
                    self.assertEqual(root.findtext(".//fog/color"), sky)
                    ambient.append(sum(map(float, root.findtext(".//scene/ambient").split()[:3])))
                self.assertGreater(ambient[0], ambient[1])
                self.assertGreater(ambient[1], ambient[2])

    def test_water_only_preserves_seed_and_calibration(self):
        for distro in ("harmonic", "jetty"):
            root = ET.fromstring(generate(distro, "--lighting", "night", "--water-only", "--static"))
            wet, clean = root.findall(".//sensor")
            self.assertEqual(wet.findtext("pose"), clean.findtext("pose"))
            self.assertEqual(wet.findtext("camera/horizontal_fov"), clean.findtext("camera/horizontal_fov"))
            self.assertEqual(clean.findtext("plugin/effects_enabled"), "false")
            self.assertEqual(wet.findtext("plugin/effects_enabled"), "true")
            self.assertEqual(wet.findtext("plugin/rain_drops"), "64")
            self.assertEqual(wet.findtext("plugin/effect_seed"), "13")
            for tag in ("shake_px", "vibration_px", "blur_sigma_px", "exposure_ms", "rolling_shutter_ms"):
                self.assertEqual(wet.findtext("plugin/" + tag), "0")


if __name__ == "__main__":
    unittest.main()
