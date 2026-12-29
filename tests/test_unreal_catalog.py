"""Catalog checks use simulated editor receipts and files, without an engine."""
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from Unreal import trial


class CatalogTest(unittest.TestCase):
    def test_inventory(self):
        shots = list(trial.catalog_shots())
        self.assertEqual(len(shots), 191)
        self.assertEqual(len({shot[0] for shot in shots}), 191)
        self.assertEqual(sum(shot[4] for shot in shots), 51)
        self.assertEqual(shots[0], ("000-Pinhole-Chase", 0, "Pinhole", 0, 1))
        self.assertEqual(shots[59], ("059-Driftward-Underside", 0, "Driftward", 0, 0))
        self.assertEqual(shots[119], ("119-Custodian-Underside", 7, "Custodian", 0, 0))
        self.assertEqual(shots[165], ("165-Harbinger-Chase", 0, "Overlord", 1, 1))
        self.assertEqual(shots[174], ("174-ShieldDrone-Underside", 0, "Skirmisher", 1, 0))
        self.assertEqual(shots[-1], ("190-Sylith-Reverse", 6, "Waymark", 0, 1))
        self.assertEqual({shot[1] for shot in shots[175:]}, set(range(8)))

    def test_private_capture(self):
        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.object(trial, "require_assets"), patch.object(trial, "build"), \
                patch.object(trial, "engine_dir", return_value=Path("Engine")), \
                patch.object(trial.time, "time_ns", return_value=71), patch.object(trial.time, "time", return_value=1), \
                patch.object(trial.sys, "argv", ["trial.py", "check", "--catalog"]), patch("builtins.print"):
            folder = Path(work) / "Catalog-71"
            frames = list(trial.catalog_shots())
            receipts = [f"DORBIT_CATALOG_SHOT {name} map={sector} mesh={mesh} paint={paint} hud={hud}"
                        for name, sector, mesh, paint, hud in frames]
            receipts.append("DORBIT_CATALOG_OK run=71 shots=191")

            def launch(*args, timeout):
                self.assertEqual(args[1], trial.REPO / "tools/background.py")
                self.assertEqual(timeout, 900)
                for flag in ("-game", "-DorbitSmoke", "-unattended", "-RenderOffscreen", "-UseFixedTimeStep",
                             "-FPS=60", "-ResX=1920", "-ResY=1080", "-DorbitCatalog=71"):
                    self.assertIn(flag, args)
                self.assertNotIn("-FlightServer=", str(args))
                log = Path(next(arg[8:] for arg in args if str(arg).startswith("-abslog=")))
                log.write_text("\n".join(receipts), encoding="utf-8")
                for name, *_ in frames:
                    # Exercise the signature, dimensions, trailer and duplicate checks.
                    image = (b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x00\x07\x80\x00\x00\x04\x38" +
                             name.encode() + bytes(4096) + b"\x00\x00\x00\x00IEND\xaeB\x60\x82")
                    (folder / f"{name}.png").write_bytes(image)

            with patch.object(trial, "run", launch):
                trial.main()
                with self.assertRaises(FileExistsError):
                    trial.main()
            first, second = [folder / f"{frame[0]}.png" for frame in frames[:2]]
            with patch.object(Path, "mkdir"), patch.object(trial, "editor_job") as editor:
                for fault in (receipts[:-1], receipts[::-1], [*receipts, receipts[-1]],
                              [line.replace("paint=1", "paint=0") for line in receipts]):
                    editor.return_value = "\n".join(fault)
                    with self.assertRaisesRegex(SystemExit, "poses"):
                        trial.main()
                editor.return_value = "\n".join(receipts)
                first.write_bytes(second.read_bytes())
                with self.assertRaisesRegex(SystemExit, "Duplicate"):
                    trial.main()
                first.write_bytes(first.read_bytes()[:-1])
                with self.assertRaisesRegex(SystemExit, "Incomplete"):
                    trial.main()
                first.unlink()
                with self.assertRaisesRegex(SystemExit, "missing"):
                    trial.main()

    def test_editor_only(self):
        with patch.object(trial, "engine_dir") as engine, patch.object(trial.sys, "stderr"):
            for args in (["check-package"], ["play"], ["check", "--motion"], ["check", "--fleet-motion"]):
                with patch.object(trial.sys, "argv", ["trial.py", *args, "--catalog"]), self.assertRaises(SystemExit):
                    trial.main()
            engine.assert_not_called()
