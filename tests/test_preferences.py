"""Exercise the packaged settings launcher without starting a game."""
import io
import os
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

from Unreal import trial


class PreferencesTest(unittest.TestCase):
    def test_only_packaged_standalone(self):
        with patch.object(trial, "check_preferences") as run, patch("sys.stderr", io.StringIO()):
            for args in (["check"], ["play"], ["check-package", "--installed", "C:/game"],
                         ["check-package", "--campaign"], ["check-package", "--network", "baseline"]):
                with patch("sys.argv", ["trial.py", *args, "--preferences"]), self.assertRaises(SystemExit):
                    trial.main()
            run.assert_not_called()
            with patch("sys.argv", ["trial.py", "check-package", "--preferences"]):
                trial.main()
            run.assert_called_once_with()

    def test_restart_and_evidence(self):
        shots = ("Mixer", "Vision", "Bindings", "HUD115", "Graphics", "HUD130",
                 "Survey115Keys", "Survey115Pad", "Survey130Keys", "Survey130Pad")

        def launch(command, *, cwd, check, timeout):
            part = len(profiles)
            self.assertTrue(check and 0 < timeout <= 600)
            self.assertEqual(command[1:3], [trial.REPO / "tools/background.py", cwd / "Dorbit.exe"])
            args = command[3:]
            for flag in ("-unattended", "-NoSound", "-RenderOffscreen", "-windowed", "-UseFixedTimeStep",
                         "-DorbitMenu", "-DorbitPreferences", "-DorbitJourneyId=42"):
                self.assertIn(flag, args)
            self.assertEqual("-DorbitReload" in args, bool(part))
            self.assertNotIn("-FlightServer", " ".join(args))
            profile = Path(next(arg[9:] for arg in args if arg.startswith("-UserDir=")))
            profiles.append(profile)
            saved = profile / "Saved"
            if not part:
                self.assertEqual(list(profile.iterdir()), [])
                saved.mkdir()
            else:
                self.assertEqual(profile, profiles[0])
            receipt = (f"DORBIT_PREFERENCES_HUD scale={130 if part else 115} target=1 radio=1 hunt=1\n"
                       f"DORBIT_PREFERENCES_OK reload={part} forward=H hudKey=W master=90 effects=60 "
                       "ambience=50 engine=50 music=40 vision=1 symbols=1 quality=0 cap=117 hud=130 radar=1\n")
            for name in shots[5:] if part else shots[:5]:
                target = saved / f"{name}.png"
                target.write_bytes(b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR" + struct.pack(">II", 1920, 1080)
                                   + name.encode() + bytes(4096))
            if part:
                if fault == "default":
                    receipt = receipt.replace("hud=130", "hud=100")
                elif fault == "caption":
                    receipt = receipt.replace("radio=1", "radio=0")
                elif fault == "replay":
                    receipt += receipt
                elif fault == "failure":
                    receipt += "DORBIT_PREFERENCES_FAIL"
                elif fault == "stale":
                    os.utime(target, (1, 1))
                elif fault == "missing":
                    target.unlink()
                elif fault == "duplicate":
                    target.write_bytes((saved / "Mixer.png").read_bytes())
            Path(next(arg[8:] for arg in args if arg.startswith("-abslog="))).write_text(receipt)

        for fault in ("default", "caption", "replay", "failure", "stale", "missing", "duplicate", None):
            profiles = []
            with (self.subTest(fault=fault), tempfile.TemporaryDirectory() as work,
                  patch.object(trial, "SAVED", Path(work)), patch.object(trial, "require_package"),
                  patch.object(trial.shutil, "copytree"), patch.object(trial.time, "time_ns", side_effect=(42, 43, 44)),
                  patch.object(trial.time, "time", return_value=2), patch("builtins.print"),
                  patch.object(trial.subprocess, "run", side_effect=launch)):
                if fault:
                    with self.assertRaises(SystemExit):
                        trial.check_preferences()
                else:
                    trial.check_preferences()
                    output = Path(work) / "Preferences-42"
                    self.assertEqual({p.stem for p in output.glob("*.png")}, set(shots))
                self.assertEqual(len(profiles), 2)
                self.assertFalse(profiles[0].exists())
