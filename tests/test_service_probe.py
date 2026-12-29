"""Verify isolated service launches and receipts without opening a desktop."""
import io
import os
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

from Unreal import trial


class ServiceProbeTest(unittest.TestCase):
    def test_requires_standalone_package_task(self):
        with patch.object(trial, "check_services") as run, patch("sys.stderr", io.StringIO()):
            for args in (["check"], ["play"], ["check-package", "--installed", "C:/test"],
                         ["check-package", "--campaign"], ["check-package", "--pilots", "2"],
                         ["check-package", "--preferences"], ["check-package", "--network", "baseline"]):
                with self.subTest(args=args), patch("sys.argv", ["trial.py", *args, "--services"]):
                    with self.assertRaises(SystemExit):
                        trial.main()
            run.assert_not_called()
            with patch("sys.argv", ["trial.py", "check-package", "--services"]):
                trial.main()
            run.assert_called_once_with()

    def test_profiles_captures_and_receipts(self):
        def launch(root, output, name, *args):
            self.assertIn("-DorbitMenu", args)
            self.assertIn("-DorbitServices", args)
            self.assertIn("-DorbitJourneyId=42", args)
            self.assertIn("-UseFixedTimeStep", args)
            self.assertNotIn("-FlightServer", " ".join(args))
            width, height = (int(next(arg.split("=")[1] for arg in args if arg.startswith("-Res" + axis + "=")))
                             for axis in ("X", "Y"))
            profile = Path(next(arg[9:] for arg in args if arg.startswith("-UserDir=")))
            self.assertTrue(profile.is_dir() and not list(profile.iterdir()))
            self.assertNotEqual(profile, root)
            profiles.append(profile)
            (profile / "Saved").mkdir()
            header = b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR"
            log = ""
            for shot in trial.SERVICE_SHOTS:
                log += f"DORBIT_SERVICE_SHOT {shot}\n"
                target = profile / "Saved" / f"Services{shot}.png"
                target.write_bytes(header + struct.pack(">II", width, height) + bytes(4096))
            log += f"DORBIT_SERVICES_OK width={width} height={height} revision=11 credits=20000\n"
            if width == 1280:
                if fault == "receipt":
                    return log.replace("credits=20000", "credits=10000")
                if fault == "order":
                    return log.replace("Fitted", "Preview")
                if fault == "replay":
                    return log + log
                if fault == "failure":
                    return log + "DORBIT_SERVICES_FAIL"
                if fault == "missing":
                    target.unlink()
                if fault == "stale":
                    os.utime(target, (1, 1))
                if fault == "header":
                    target.write_bytes(bytes(16) + struct.pack(">II", width, height) + bytes(4096))
                if fault == "size":
                    target.write_bytes(header + struct.pack(">II", 1920, 1080) + bytes(4096))
            return log

        for fault in ("receipt", "order", "replay", "failure", "missing", "stale", "header", "size", None):
            profiles = []
            with (self.subTest(fault=fault), tempfile.TemporaryDirectory() as work,
                  patch.object(trial, "SAVED", Path(work)), patch.object(trial, "require_package"),
                  patch.object(trial.shutil, "copytree"), patch.object(trial.time, "time_ns", return_value=42),
                  patch.object(trial.time, "time", return_value=2),
                  patch.object(trial, "package_job", side_effect=launch), patch("builtins.print")):
                if fault:
                    with self.assertRaises(SystemExit):
                        trial.check_services()
                else:
                    trial.check_services()
                    for size in ("1920x1080", "1280x720"):
                        saved = Path(work) / "Services-42" / size
                        expected = ("Hull", "Swap", "Plan", "Quote", "Fitted", "Contract", "Automation",
                                    "Preview", "Berth", "Palette", "Hotbar", "Picker", "Layout")
                        self.assertEqual({p.name for p in saved.glob("*.png")},
                                         {f"Services{shot}.png" for shot in expected})
                self.assertEqual(len(set(profiles)), 2)
                self.assertFalse(any(path.exists() for path in profiles))


if __name__ == "__main__":
    unittest.main()
