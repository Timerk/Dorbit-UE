"""Exercise the boss motion launcher with synthetic logs and frame envelopes."""
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from Unreal import trial


class BossMotionTest(unittest.TestCase):
    def test_isolated_package_only(self):
        with patch.object(trial, "check_boss_motion") as run:
            with patch.object(trial.sys, "argv", ["trial.py", "check-package", "--boss-motion"]):
                trial.main()
            run.assert_called_once_with()
            for args in (["check"], ["play"], ["check-package", "--installed", "copy"],
                         ["check-package", "--campaign"], ["check-package", "--pilots", "2"]):
                with patch.object(trial.sys, "argv", ["trial.py", *args, "--boss-motion"]), \
                        patch.object(trial.sys, "stderr"), self.assertRaises(SystemExit):
                    trial.main()
            run.assert_called_once_with()

    def test_uses_disposable_copy_and_fixed_step(self):
        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.object(trial, "require_package"), patch.object(trial.shutil, "copytree") as copy, \
                patch.object(trial.time, "time_ns", return_value=701), patch.object(trial, "package_job") as job, \
                patch.object(trial, "check_boss_result") as check, patch("builtins.print"):
            trial.check_boss_motion()
            root, folder, name, *args = job.call_args.args
            self.assertEqual(copy.call_args.args, (trial.WINDOWS, root))
            self.assertFalse(root.exists())
            self.assertEqual(folder, Path(work) / "Boss-701")
            self.assertEqual(name, "Boss")
            for flag in ("-DorbitJourneyId=701", "-DorbitBossMotion=701", "-DorbitCrew",
                         "-DorbitOutpost", "-UseFixedTimeStep", "-FPS=60"):
                self.assertIn(flag, args)
            self.assertEqual(check.call_args.args[1], root / "Dorbit/Saved/Boss-701")

    def test_receipt_sequence_and_images(self):
        rows = [f"DORBIT_BOSS_CUE frame={i} name={name} drones={n} shield={shield} hull={hp}"
                for i, name, n, shield, hp in trial.BOSS_CUES]
        rows.append("DORBIT_BOSS_OK frames=240 ticks=480 volleys=8 victory=15 hud=1")
        log = "\n".join(rows)
        with tempfile.TemporaryDirectory() as work, patch("builtins.print"):
            frames = Path(work)
            folder = frames / "verified"
            folder.mkdir()
            for bad in (rows[:-1], rows[1:], rows[::-1], rows + rows, [row.replace("drones=3", "drones=2") for row in rows]):
                with self.assertRaisesRegex(SystemExit, "Boss cues"):
                    trial.check_boss_result("\n".join(bad), frames, 0, folder)
            with self.assertRaisesRegex(SystemExit, "240 consecutive"):
                trial.check_boss_result(log, frames, 0, folder)
            for i in range(240):
                (frames / f"Frame-{i:03d}.png").write_bytes(
                    b"\x89PNG\r\n\x1a\n" + bytes(8) + bytes.fromhex("0000078000000438") +
                    bytes([i]) * 4096 + b"\x00\x00\x00\x00IEND\xaeB\x60\x82")
            trial.check_boss_result(log, frames, 0, folder)
            self.assertEqual(len(list(folder.glob("*.png"))), 240)
            (frames / "Frame-030.png").write_bytes((frames / "Frame-052.png").read_bytes())
            with self.assertRaisesRegex(SystemExit, "Repeated"):
                trial.check_boss_result(log, frames, 0, folder)
            (frames / "Frame-113.png").write_bytes(bytes(1024))
            with self.assertRaisesRegex(SystemExit, "Missing or stale"):
                trial.check_boss_result(log, frames, 0, folder)
