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

    def test_hud_gallery_requires_both_tests_and_all_stills(self):
        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.object(trial, "require_assets"), patch.object(trial, "build"), \
                patch.object(trial.time, "time_ns", return_value=71), patch("builtins.print"), \
                patch.object(trial, "editor_job", return_value="DORBIT_HUD_OK run=71 shots=7") as editor:
            report = Path(work) / "HUDTests-71"
            report.mkdir()
            path = report / "index.json"
            results = {"failed": 0, "tests": []}
            path.write_text(trial.json.dumps(results))
            with self.assertRaisesRegex(SystemExit, "cockpit tests"):
                trial.check_hud_gallery(None)
            self.assertEqual(editor.call_count, 1)
            for name in ("Cockpit", "ContactOverlay"):
                results["tests"].append({"fullTestPath": "Dorbit.Flight." + name, "state": "Success"})
            path.write_text(trial.json.dumps(results))
            with self.assertRaisesRegex(SystemExit, "missing"):
                trial.check_hud_gallery(None)
            self.assertIn("-DorbitSmoke", editor.call_args.args)
            self.assertIn("-DorbitHUDGallery=71", editor.call_args.args)
            self.assertEqual(editor.call_args.kwargs["timeout"], 360)
            for index, (variant, (width, height, flags)) in enumerate(trial.HUD_VARIANTS.items(), 72):
                with self.subTest(variant=variant), patch.object(trial.time, "time_ns", return_value=index), \
                        patch.object(trial, "check_catalog_images") as images:
                    folder = Path(work) / f"HUDTests-{index}"
                    folder.mkdir()
                    (folder / "index.json").write_text(trial.json.dumps(results))
                    count = 98 if variant == "motion" else 7
                    editor.return_value = f"DORBIT_HUD_OK run={index} shots={count}"
                    trial.check_hud_gallery(None, variant)
                    for flag in (f"-ResX={width}", f"-ResY={height}", *flags):
                        self.assertIn(flag, editor.call_args.args)
                    self.assertEqual(images.call_args.kwargs["size"], (width, height))
                    expected = images.call_args.args[1]
                    self.assertEqual(len(expected), count)
                    self.assertEqual(expected[-2:], ["Frame-096.png", "Frame-097.png"] if variant == "motion"
                                     else ["Entrance.png", "Rescue.png"])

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

    def test_selected_views(self):
        self.assertEqual(trial.select_views("5,175-177,176", 191), [5, 175, 176, 177])
        for bad in ("", "191", "9-3", "a", "3-", "-1"):
            with self.assertRaises(SystemExit):
                trial.select_views(bad, 191)
        with patch.object(trial.sys, "argv", ["trial.py", "check", "--views", "1"]), \
                patch.object(trial.sys, "stderr"), self.assertRaises(SystemExit):
            trial.main()

    def test_sector_motion(self):
        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.object(trial, "require_assets"), patch.object(trial, "build"), \
                patch.object(trial, "engine_dir", return_value=Path("Engine")), \
                patch.object(trial.time, "time_ns", return_value=82), patch.object(trial.time, "time", return_value=1), \
                patch.object(trial.sys, "argv", ["trial.py", "check", "--sector-motion"]), patch("builtins.print"):
            folder = Path(work) / "SectorMotion-82"
            receipts = []
            sites = (("M2", 1), ("M3", 2), ("M4", 3), ("M5", 7), ("Vashar", 4), ("Korrath", 5), ("Sylith", 6))
            for n in range(840):
                site, sector = sites[n // 120]
                side = "Approach" if n % 120 < 60 else "Reverse"
                receipts.append(f"DORBIT_SECTOR_FRAME {n:03d} {site} {side} map={sector} tick={n % 60 * 2} hud=1")
            receipts.append("DORBIT_SECTOR_OK run=82 takes=14 frames=840")

            def launch(*args, timeout):
                self.assertEqual(args[1], trial.REPO / "tools/background.py")
                self.assertEqual(timeout, 1200)
                for flag in ("-game", "-DorbitSmoke", "-unattended", "-RenderOffscreen", "-UseFixedTimeStep",
                             "-FPS=60", "-ResX=1920", "-ResY=1080", "-DorbitSectorMotion=82"):
                    self.assertIn(flag, args)
                self.assertNotIn("-FlightServer=", str(args))
                log = Path(next(arg[8:] for arg in args if str(arg).startswith("-abslog=")))
                log.write_text("\n".join(receipts), encoding="utf-8")
                for n in range(840):
                    image = (b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x00\x07\x80\x00\x00\x04\x38" +
                             n.to_bytes(2, "big") + bytes(4096) + b"\x00\x00\x00\x00IEND\xaeB\x60\x82")
                    (folder / f"Frame-{n:03d}.png").write_bytes(image)

            with patch.object(trial, "run", launch):
                trial.main()
            with patch.object(Path, "mkdir"), patch.object(trial, "editor_job") as editor:
                for fault in (receipts[:-1], [*receipts, receipts[-1]], receipts[::-1],
                              [line.replace("tick=118", "tick=117") for line in receipts]):
                    editor.return_value = "\n".join(fault)
                    with self.assertRaisesRegex(SystemExit, "receipt"):
                        trial.main()
                editor.return_value = "\n".join(receipts)
                first = folder / "Frame-000.png"
                first.write_bytes((folder / "Frame-001.png").read_bytes())
                with self.assertRaisesRegex(SystemExit, "Duplicate"):
                    trial.main()
                first.unlink()
                with self.assertRaisesRegex(SystemExit, "missing"):
                    trial.main()

    def test_contact_motion(self):
        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.object(trial, "require_assets"), patch.object(trial, "build"), \
                patch.object(trial.time, "time_ns", return_value=40), patch.object(trial, "editor_job") as editor, \
                patch.object(trial, "check_catalog_images") as images, patch("builtins.print"):
            stages = ("Free", "Lock", "Shield", "Break", "Hull", "Kill")
            lines = [f"DORBIT_CONTACT_CUE frame={n:03d} {name} {cue} shots={count} shield={shield} hull={hull}"
                     for name, cues in trial.CONTACT_CUES for cue, (n, count, shield, hull) in zip(stages, cues)]
            lines.append("DORBIT_CONTACT_OK run=40 frames=240")
            editor.return_value = "\n".join(lines)
            trial.check_contact_motion(Path("Engine"))
            self.assertIn("-DorbitSmoke", editor.call_args.args)
            self.assertIn("-DorbitContactMotion=40", editor.call_args.args)
            self.assertIn("-FPS=60", editor.call_args.args)
            self.assertEqual(images.call_args.args[1], [f"Frame-{n:03d}.png" for n in range(240)])
            with patch.object(Path, "mkdir"):
                for fault in (lines[:-1], lines[::-1], [s.replace("shield=304", "shield=0") for s in lines]):
                    editor.return_value = "\n".join(fault)
                    with self.assertRaisesRegex(SystemExit, "receipt"):
                        trial.check_contact_motion(Path("Engine"))

    def test_banking(self):
        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.object(trial, "require_assets"), patch.object(trial, "build"), \
                patch.object(trial, "engine_dir", return_value=Path("Engine")), \
                patch.object(trial.time, "time_ns", return_value=39), patch.object(trial.time, "time", return_value=1), \
                patch.object(trial.sys, "argv", ["trial.py", "check", "--banking"]), patch("builtins.print"):
            folder = Path(work) / "Banking-39"
            stems = [f"{i:02d}-{trial.FLEET[i // 2]}-{'Right' if i % 2 else 'Left'}" for i in range(24)]
            receipts = [f"DORBIT_BANK_SHOT {stem} boost=1 fire=1 bar=1" for stem in stems]
            receipts.append("DORBIT_BANK_OK run=39 shots=24")

            def launch(*args, timeout):
                self.assertEqual(args[1], trial.REPO / "tools/background.py")
                self.assertEqual(timeout, 900)
                for flag in ("-game", "-DorbitSmoke", "-unattended", "-RenderOffscreen", "-UseFixedTimeStep",
                             "-FPS=60", "-ResX=1920", "-ResY=1080", "-DorbitBanking=39"):
                    self.assertIn(flag, args)
                for flag in ("-FlightServer=", "-DorbitJourney", "-DorbitFleetMotion=", "-DorbitCatalog="):
                    self.assertNotIn(flag, str(args))
                log = Path(next(arg[8:] for arg in args if str(arg).startswith("-abslog=")))
                log.write_text("\n".join(receipts), encoding="utf-8")
                for stem in stems:
                    image = (b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x00\x07\x80\x00\x00\x04\x38" +
                             stem.encode() + bytes(4096) + b"\x00\x00\x00\x00IEND\xaeB\x60\x82")
                    (folder / f"{stem}.png").write_bytes(image)

            with patch.object(trial, "run", launch):
                trial.main()
                with self.assertRaises(FileExistsError):
                    trial.main()
            with patch.object(Path, "mkdir"), patch.object(trial, "editor_job") as editor:
                for fault in (receipts[:-1], receipts[::-1], [*receipts, receipts[-1]],
                              [line.replace("fire=1", "fire=0") for line in receipts],
                              [line.replace("bar=1", "bar=0") for line in receipts]):
                    editor.return_value = "\n".join(fault)
                    with self.assertRaisesRegex(SystemExit, "receipt"):
                        trial.main()
                editor.return_value = "\n".join(receipts)
                first = folder / "00-Pinhole-Left.png"
                first.write_bytes((folder / "01-Pinhole-Right.png").read_bytes())
                with self.assertRaisesRegex(SystemExit, "Duplicate"):
                    trial.main()
                first.unlink()
                with self.assertRaisesRegex(SystemExit, "missing"):
                    trial.main()

    def test_haven_motion(self):
        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.object(trial, "require_assets"), patch.object(trial, "build"), \
                patch.object(trial, "engine_dir", return_value=Path("Engine")), \
                patch.object(trial.time, "time_ns", return_value=93), patch.object(trial.time, "time", return_value=1), \
                patch.object(trial.sys, "argv", ["trial.py", "check", "--haven-motion"]), patch("builtins.print"):
            folder = Path(work) / "Haven-93"
            receipts = [f"DORBIT_HAVEN_FRAME {tick // 2:03d} tick={tick} bar={int(tick >= 255)}"
                        for tick in range(0, 300, 2)]
            receipts.append("DORBIT_HAVEN_OK run=93 model=Havenframe slot=1 frames=150")

            def launch(*args, timeout):
                self.assertEqual(args[1], trial.REPO / "tools/background.py")
                self.assertEqual(timeout, 600)
                for flag in ("-game", "-DorbitSmoke", "-unattended", "-RenderOffscreen", "-UseFixedTimeStep",
                             "-FPS=60", "-ResX=1920", "-ResY=1080", "-DorbitHavenMotion=93"):
                    self.assertIn(flag, args)
                for flag in ("-FlightServer=", "-DorbitJourney", "-DorbitFleetMotion="):
                    self.assertNotIn(flag, str(args))
                log = Path(next(arg[8:] for arg in args if str(arg).startswith("-abslog=")))
                log.write_text("\n".join(receipts), encoding="utf-8")
                for n in range(150):
                    image = (b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x00\x07\x80\x00\x00\x04\x38" +
                             bytes([min(n, 128)]) + bytes(4096) + b"\x00\x00\x00\x00IEND\xaeB\x60\x82")
                    (folder / f"Launch-{n:03d}.png").write_bytes(image)

            with patch.object(trial, "run", launch):
                trial.main()
                with self.assertRaises(FileExistsError):
                    trial.main()
            with patch.object(Path, "mkdir"), patch.object(trial, "editor_job") as editor:
                for fault in (receipts[:-1], receipts[::-1], [*receipts, receipts[-1]],
                              [line.replace("tick=256 bar=1", "tick=256 bar=0") for line in receipts],
                              [line.replace("slot=1", "slot=0") for line in receipts]):
                    editor.return_value = "\n".join(fault)
                    with self.assertRaisesRegex(SystemExit, "receipt"):
                        trial.main()
                editor.return_value = "\n".join(receipts)
                first = folder / "Launch-004.png"
                first.write_bytes((folder / "Launch-005.png").read_bytes())
                with self.assertRaisesRegex(SystemExit, "Duplicate"):
                    trial.main()
                first.unlink()
                with self.assertRaisesRegex(SystemExit, "missing"):
                    trial.main()

    def test_editor_only(self):
        with patch.object(trial, "engine_dir") as engine, patch.object(trial.sys, "stderr"):
            for option in ("--catalog", "--sector-motion", "--banking", "--haven-motion", "--contact-motion"):
                for args in (["check-package"], ["play"], ["check", "--motion"], ["check", "--fleet-motion"],
                             ["check", "--sector-motion" if option == "--catalog" else "--catalog"]):
                    with patch.object(trial.sys, "argv", ["trial.py", *args, option]), self.assertRaises(SystemExit):
                        trial.main()
            engine.assert_not_called()
