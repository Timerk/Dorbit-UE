"""Check the UE trial launcher without requiring a Windows SDK or signing key."""
import importlib.util
import io
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

from tools import export_scene


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("trial", ROOT / "Unreal/trial.py")
trial = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(trial)


class ScenePreparationTest(unittest.TestCase):
    def test_campaign_requires_two_ordered_paths_across_relaunch(self):
        for resume, steps in [(False, range(1, 47)), (True, range(47, 65))]:
            log = ""
            for channel in ("Public", "Private"):
                log += "".join(f"DORBIT_MISSION {channel} {i} name tick={i * 12}\n" for i in steps)
                log += f"DORBIT_STORY_OK channel={channel} resume={int(resume)}\n"
            with patch("builtins.print"):
                trial.check_campaign_log(log, resume)
                for bad in (log + log, log.replace("Private", "Public"), log.replace("Public ", "", 1),
                            log.replace(f"resume={int(resume)}", "resume=2")):
                    with self.assertRaises(SystemExit):
                        trial.check_campaign_log(bad, resume)

    def test_packaged_approach_requires_both_stops_and_every_frame(self):
        receipt = ("DORBIT_STOP lane=Alpha allLanes=1\nDORBIT_STOP lane=Bravo allLanes=1\n"
                   "DORBIT_APPROACH_OK frames=2 interrupted=1 steering=1\nDORBIT_DEFENSE_OK")
        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.object(trial, "require_package"), patch.object(trial.shutil, "copytree"), \
                patch.object(trial.time, "time_ns", side_effect=range(6)), \
                patch.object(trial.time, "time", return_value=100), patch("builtins.print"):
            def launch(root, output, name, *args):
                self.assertIn("-DorbitCrew", args)
                self.assertIn("-DorbitOutpost", args)
                frames = root / "Dorbit/Saved" / output.name
                for i in range(count):
                    (frames / f"Frame-{i:04d}.png").write_bytes(bytes(16) + struct.pack(">II", 1920, 1080) + bytes(4096))
                return result

            with patch.object(trial, "package_job", side_effect=launch):
                for result, count in [(receipt.replace("Bravo", "Alpha"), 2),
                                      (receipt.replace("allLanes=1", "allLanes=0", 1), 2),
                                      (receipt.replace("steering=1", "steering=0"), 2),
                                      (receipt.replace("frames=2", "frames=0"), 2), (receipt, 1)]:
                    with self.assertRaises(SystemExit):
                        trial.check_approach_motion()
                count = 2
                trial.check_approach_motion()
                self.assertEqual(len(list((Path(work) / "Approach-5").glob("Frame-*.png"))), 2)

    def test_departure_requires_guest_flight_and_a_confirmed_kill(self):
        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.object(trial, "require_package"), patch.object(trial.shutil, "copytree"), \
                patch.object(trial.time, "time_ns", side_effect=range(4)), \
                patch.object(trial, "check_images") as images, patch("builtins.print"):
            with patch.object(trial, "package_job") as launch:
                for frames, kills in [(127, 1), (1801, 1), (250, 0)]:
                    launch.return_value = f"DORBIT_HUNT_OK frames={frames} kills={kills}"
                    with self.assertRaises(SystemExit):
                        trial.check_departure()
                images.assert_not_called()
                launch.return_value = "DORBIT_HUNT_OK frames=250 kills=1"
                trial.check_departure()
                for flag in ("-DorbitJourney", "-DorbitBayShot", "-DorbitHuntRun=3", "-DorbitJourneyId=3"):
                    self.assertIn(flag, launch.call_args.args)
                self.assertEqual(list(images.call_args.args[1]), [f"Frame-{i:04d}.png" for i in range(250)])

    def test_motion_requires_every_frame_from_a_fresh_directory(self):
        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.object(trial, "require_assets"), patch.object(trial, "build"), \
                patch.object(trial, "editor_job", return_value="DORBIT_TRIAL_SMOKE_OK") as editor, \
                patch.object(trial, "check_capture") as capture, patch.object(trial.time, "time_ns", return_value=42):
            trial.check_motion(Path("Engine"))
            self.assertIn("-DorbitMotion=42", editor.call_args.args)
            self.assertIn("-DorbitSmoke", editor.call_args.args)
            self.assertEqual([call.args[0] for call in capture.call_args_list],
                             [Path(work) / "Motion-42" / f"Frame-{i:03d}.png" for i in range(300)])
            with self.assertRaises(FileExistsError):
                trial.check_motion(Path("Engine"))
            capture.reset_mock()
            editor.return_value = "DORBIT_SALVO_OK frames=120 hits=2 missed=2"
            trial.check_motion(Path("Engine"), salvo=True)
            self.assertIn("-DorbitSalvoMotion=42", editor.call_args.args)
            self.assertEqual([call.args[0] for call in capture.call_args_list],
                             [Path(work) / "Salvo-42" / f"Frame-{i:03d}.png" for i in range(120)])
            trial.time.time_ns.return_value = 43
            trial.check_motion(Path("Engine"), salvo=True, side=True)
            self.assertIn("-DorbitSalvoSide", editor.call_args.args)
            self.assertIn("-DorbitSalvoMotion=43", editor.call_args.args)
            trial.time.time_ns.return_value = 44
            editor.return_value = "DORBIT_TRIAL_SMOKE_OK"
            with self.assertRaisesRegex(SystemExit, "did not complete"):
                trial.check_motion(Path("Engine"), salvo=True)

    def test_blast_motion_requires_hud_receipt_and_thirteen_seconds(self):
        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.object(trial, "require_assets"), patch.object(trial, "build"), \
                patch.object(trial, "editor_job", return_value="DORBIT_BLAST_OK frames=390 hud=1") as editor, \
                patch.object(trial, "check_catalog_images") as images, patch.object(trial.time, "time_ns", return_value=42):
            trial.check_motion(Path("Engine"), blast=True)
            for flag in ("-DorbitBlastMotion=42", "-DorbitSmoke", "-UseFixedTimeStep", "-FPS=60"):
                self.assertIn(flag, editor.call_args.args)
            self.assertEqual(images.call_args.args[0], Path(work) / "Blast-42")
            self.assertEqual(images.call_args.args[1], [f"Frame-{i:03d}.png" for i in range(390)])
            trial.time.time_ns.return_value = 43
            editor.return_value = "DORBIT_BLAST_OK frames=390 hud=0"
            with self.assertRaisesRegex(SystemExit, "did not complete"):
                trial.check_motion(Path("Engine"), blast=True)

    def test_fleet_motion_requires_named_clips_and_fresh_full_hd_frames(self):
        names = ("Pinhole", "Waymark", "Longwake", "Crosswind", "Ballast", "Farreach",
                 "Breakline", "Parallax", "Longspan", "Havenframe", "Watchpost", "Driftward")
        clips = [f"LogFlightTrial: Display: DORBIT_FLEET_CLIP {name} frames=30" for name in names]
        sites = ("FerryTransponder", "Lifeboat", "SlingRing", "BellTower", "Memorial")
        shots = [f"LogFlightTrial: Display: DORBIT_FLEET_SITE {name}" for name in sites]
        receipt = "\n".join([*clips, *shots, "DORBIT_FLEET_OK hulls=12"])
        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.object(trial, "require_assets"), patch.object(trial, "build"), \
                patch.object(trial, "engine_dir", return_value=Path("Engine")), \
                patch.object(trial.sys, "argv", ["trial.py", "check", "--fleet-motion"]), \
                patch.object(trial.time, "time", return_value=42), patch.object(trial.time, "time_ns") as clock:
            def launch(*args, timeout):
                self.assertEqual(args[1], ROOT / "tools/background.py")
                self.assertEqual(timeout, 600)
                for flag in ("-game", "-DorbitSmoke", "-unattended", "-RenderOffscreen", "-UseFixedTimeStep",
                             "-FPS=60", "-ResX=1920", "-ResY=1080", f"-DorbitFleetMotion={clock.return_value}"):
                    self.assertIn(flag, args)
                self.assertNotIn("-FlightServer=", str(args))
                log = Path(next(arg[8:] for arg in args if str(arg).startswith("-abslog=")))
                log.write_text(result)
                if result == receipt:
                    frames = Path(work) / f"Fleet-{clock.return_value}"
                    for i, name in enumerate(names):
                        for frame in range(30):
                            (frames / f"{i:02d}-{name}-{frame:03d}.png").write_bytes(image)
                    for site in sites:
                        (stills / f"{site}.png").write_bytes(image)
                    if fault:
                        fault(frames / "11-Driftward-029.png")

            with patch.object(trial, "run", side_effect=launch), patch("builtins.print"):
                for i, result in enumerate(("", receipt.replace("Waymark", "Pinhole"),
                                            receipt.replace("frames=30", "frames=300", 1),
                                            receipt.replace("hulls=12", "hulls=120"),
                                            receipt.replace(shots[0], ""),
                                            receipt.replace(shots[-1], shots[1]),
                                            receipt + "\n" + clips[0])):
                    clock.return_value = i
                    with self.subTest(result=result), self.assertRaisesRegex(SystemExit, "Fleet motion"):
                        trial.main()
                result = receipt
                image = bytes(16) + struct.pack(">II", 1920, 1080) + bytes(4096)
                faults = ((lambda path: path.unlink(), "Driftward"),
                          (lambda path: path.with_name("unexpected.png").write_bytes(image), "unexpected.png"),
                          (lambda path: trial.os.utime(path, (1, 1)), "stale"),
                          (lambda path: path.write_bytes(bytes(4096)), "1920 x 1080"),
                          (lambda _: (stills / "FerryTransponder.png").unlink(), "FerryTransponder"),
                          (lambda _: (stills / "extra.png").write_bytes(image), "extra.png"),
                          (lambda _: trial.os.utime(stills / "Memorial.png", (1, 1)), "stale"),
                          (lambda _: (stills / "SlingRing.png").write_bytes(bytes(4096)), "1920 x 1080"))
                for i, (fault, error) in enumerate(faults, 10):
                    clock.return_value = i
                    stills = Path(work) / f"RollCall-{i}"
                    with self.subTest(error=error), self.assertRaisesRegex(SystemExit, error):
                        trial.main()
                fault = None
                clock.return_value = 20
                stills = Path(work) / "RollCall-20"
                trial.main()
                with self.assertRaises(FileExistsError):
                    trial.main()

    def test_fleet_motion_is_exclusive_and_editor_only(self):
        with patch.object(trial, "engine_dir") as engine, patch.object(trial.sys, "stderr"):
            for args in (["check-package"], ["play"], ["check", "--motion"], ["check", "--journey"]):
                with patch.object(trial.sys, "argv", ["trial.py", *args, "--fleet-motion"]), self.assertRaises(SystemExit):
                    trial.main()
            engine.assert_not_called()

    def test_logged_import_error_is_fatal_even_with_zero_exit(self):
        result = trial.subprocess.CompletedProcess([], 0, stdout=b"ERROR: missing resource")
        with patch.object(export_scene.subprocess, "run", return_value=result), \
                patch.object(export_scene.sys, "stdout"), self.assertRaises(SystemExit):
            export_scene.headless(["godot"], "--import")

    def test_reuse_requires_matching_exporter_and_complete_scene(self):
        with tempfile.TemporaryDirectory() as folder, \
                patch.object(export_scene, "SCENE", Path(folder)), \
                patch.object(export_scene.sys, "argv", ["export_scene.py", "--reuse"]), \
                patch.object(export_scene.subprocess, "check_output", return_value="wrong version") as probe, \
                patch.dict(export_scene.os.environ, {"GODOT": "godot"}):
            mesh = Path(folder) / "Waymark.mesh"
            mesh.write_bytes(b"mesh")
            marker = Path(folder) / ".exported"
            marker.write_text(json.dumps({"key": export_scene.cache_key(), "files": {"Waymark.mesh": 4}}))
            export_scene.main()
            probe.assert_not_called()
            with patch.object(export_scene, "cache_key", return_value="new"):
                with self.assertRaisesRegex(SystemExit, "Expected Godot"):
                    export_scene.main()
            mesh.unlink()
            with self.assertRaisesRegex(SystemExit, "Expected Godot"):
                export_scene.main()


class InstalledPackageTest(unittest.TestCase):
    files = ("Dorbit.exe", "Dorbit/Binaries/Win64/Dorbit.exe", "Dorbit/Content/Paks/Dorbit-Windows.pak",
             "Dorbit/Content/Paks/Dorbit-Windows.utoc", "Dorbit/Content/Paks/Dorbit-Windows.ucas",
             "Dorbit/Content/Paks/global.utoc", "Engine/Binaries/Win64/runtime.dll")

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name).resolve()
        self.source = root / "Windows"
        self.installed = root / "Installed Game"
        self.saved = root / "Test Results"
        for name in self.files:
            path = self.source / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"release")
        shutil.copytree(self.source, self.installed)
        for mock in (patch.multiple(trial, WINDOWS=self.source, SAVED=self.saved), patch("builtins.print"),
                     patch.object(trial.sys, "stderr")):
            mock.start()
            self.addCleanup(mock.stop)
        run = patch.object(trial.subprocess, "run")
        self.run_game = run.start()
        self.addCleanup(run.stop)

    def invoke(self, *args, task="check-package"):
        with patch.object(trial.sys, "argv", ["trial.py", task, *map(str, args)]):
            trial.main()

    def path_arg(self, command, flag):
        value, = [arg.removeprefix(flag) for arg in command[3:] if arg.startswith(flag)]
        return Path(value)

    def test_issued_package_uses_private_desktop_and_only_accepted_flights_mix_audio(self):
        file = self.source.parent / "synthetic.pilot.json"
        file.touch()
        profiles = []

        def launch(command, *, cwd, timeout, check):
            self.assertEqual(command[:3], [trial.sys.executable, ROOT / "tools/background.py", cwd / "Dorbit.exe"])
            self.assertTrue(check)
            self.assertEqual(timeout, 600)
            self.assertNotEqual(cwd, self.source)
            self.assertEqual(cwd == self.installed, bool(installed))
            self.assertTrue((cwd / "Dorbit/Binaries/Win64/Dorbit.exe").is_file())
            self.assertNotIn(str(file), str(command))
            for flag in ("-DorbitIssued=" + mode, "-FlightServer=127.0.0.1:8123", "-unattended", "-RenderOffscreen"):
                self.assertIn(flag, command)
            self.assertNotIn("-DorbitPairTest", command)
            self.assertNotIn("-UseFixedTimeStep", command)
            self.assertEqual("-DeterministicAudio" in command, mode == "accepted")
            self.assertEqual("-NoSound" in command, mode == "rejected")
            profile = self.path_arg(command, "-UserDir=")
            self.assertTrue(profile.is_dir())
            self.assertFalse(profile.is_relative_to(cwd))
            self.assertNotIn(profile, profiles)
            profiles.append(profile)
            log = self.path_arg(command, "-abslog=")
            self.assertTrue(log.is_relative_to(self.saved))
            log.write_text("".join(f"LogIssuedFlight: Display: DORBIT_ISSUED_{s}\n" for s in receipts))

        self.run_game.side_effect = launch
        with patch.dict(trial.os.environ, {"DORBIT_PILOT_FILE": str(file)}), patch.object(trial, "engine_dir") as engine:
            for installed in ([], ["--installed", self.installed]):
                for mode, receipts in [
                    ("accepted", ["DOCK ack=1", "REJOIN ack=4", "CLICK", "LASER", "DAMAGE", "DRIVE", "BELL", "SPACE", "MUSIC", "THREAT", "MUTED", "VOICE", "ACCEPTED_OK"]),
                    ("rejected", ["CLOSED", "CLOSED", "REJECTED_OK"]),
                ]:
                    self.invoke("--issued", mode, "--endpoint", "127.0.0.1:8123", *installed)
                    self.assertFalse(profiles[-1].exists())
            engine.assert_not_called()
        self.assertEqual(self.run_game.call_count, 4)

    def test_issued_package_requires_loopback_file_and_complete_audio_receipts(self):
        with patch.dict(trial.os.environ, {"DORBIT_PILOT_FILE": ""}):
            with self.assertRaisesRegex(SystemExit, "DORBIT_PILOT_FILE"):
                self.invoke("--issued", "accepted")
        with patch.dict(trial.os.environ, {"DORBIT_PILOT_FILE": str(Path(__file__).resolve())}):
            with self.assertRaisesRegex(SystemExit, "127"):
                self.invoke("--issued", "accepted", "--endpoint", "192.0.2.1:7777")
            with self.assertRaises(SystemExit):
                self.invoke("--issued", "accepted", task="check-pair")
            self.run_game.assert_not_called()
            log = "".join(f"LogIssuedFlight: Display: DORBIT_ISSUED_{s}\n"
                          for s in ("DOCK", "REJOIN", "CLICK", "DAMAGE", "DRIVE", "BELL", "SPACE", "MUSIC", "THREAT", "MUTED", "VOICE", "ACCEPTED_OK"))
            self.run_game.side_effect = lambda cmd, **kw: self.path_arg(cmd, "-abslog=").write_text(log)
            with self.assertRaisesRegex(SystemExit, "receipts"):
                self.invoke("--issued", "accepted")

    def test_installed_is_explicit_and_requires_the_matching_standalone(self):
        for args in (("--installed",), ("--installed", "Windows"), ("--installed", self.installed / "Dorbit.exe"),
                     ("--installed", self.installed / "missing")):
            with self.subTest(args=args), self.assertRaises(SystemExit):
                self.invoke(*args)
        with self.assertRaises(SystemExit):
            self.invoke("--installed", self.installed, task="play")
        with patch.object(trial, "SAVED", self.installed / "Saved"), self.assertRaisesRegex(SystemExit, "output"):
            self.invoke("--installed", self.installed)
        for name in self.files:
            path = self.installed / name
            path.write_bytes(b"changed")
            with self.subTest(name=name), self.assertRaisesRegex(SystemExit, "differs"):
                self.invoke("--installed", self.installed)
            path.write_bytes(b"release")
        extra = self.installed / "Dorbit/Content/Paks/patch.pak"
        extra.write_bytes(b"patch")
        with self.assertRaisesRegex(SystemExit, "differs"):
            self.invoke("--installed", self.installed)
        extra.unlink()
        (self.installed / "Dorbit.exe").unlink()
        with self.assertRaisesRegex(SystemExit, "differs"):
            self.invoke("--installed", self.installed)
        (self.source / "Dorbit.exe").unlink()
        with self.assertRaisesRegex(SystemExit, "package task"):
            self.invoke("--installed", self.source)
        self.run_game.assert_not_called()
        self.assertFalse(self.saved.exists())

    def test_installed_never_uses_an_existing_capture(self):
        old = self.installed / "Dorbit/Saved" / (trial.CAPTURES[0] + ".png")
        old.parent.mkdir(parents=True)
        old.write_bytes(b"player")
        self.run_game.side_effect = lambda cmd, **kw: self.path_arg(cmd, "-abslog=").write_text("DORBIT_TRIAL_SMOKE_OK")
        with self.assertRaisesRegex(SystemExit, "Missing or stale image") as failure:
            self.invoke("--installed", self.installed)
        profile = self.path_arg(self.run_game.call_args.args[0], "-UserDir=")
        self.assertIn(str(profile / "Saved" / old.name), str(failure.exception))
        self.assertFalse(profile.exists())
        self.assertEqual(old.read_bytes(), b"player")

    def test_installed_checks_every_stage_from_one_disposable_profile(self):
        player = self.installed / "Dorbit/Saved/Config/GameUserSettings.ini"
        player.parent.mkdir(parents=True)
        player.write_bytes(b"player")
        before = {p: p.read_bytes() for p in self.installed.rglob("*") if p.is_file()}
        upgrade = "DORBIT_UPGRADE_OK returning={} credits=135 rounds=9910 revision=20"
        crew = "DORBIT_GUIDANCE_OK pad_job=1 cancel=1 story_gate=1\nDORBIT_CREW_OK returning={} step=1 tracked=0 hunts=3 credits=18300 revision=4"
        route = upgrade.format(1) + "\nDORBIT_ROUTES_OK jumps=7 map=0\nDORBIT_ARENA_OK map=4 wave=1 active=3 cruise_blocked=keyboard,pad"
        stages = [
            ("DorbitSmoke", "DORBIT_TRIAL_SMOKE_OK", trial.CAPTURES),
            ("DorbitJourney", upgrade.format(0), ("Forecast", "Collectors", "Cargo", "Boosts", "Shipyard")),
            ("DorbitReturn", route, ("Sector2", "Sector3", "Sector4", "Sector5", "Arena", "ArenaLocal", "ArenaNetwork",
                                     "LongspanLasers", "LongspanGenerators")),
            ("DorbitCrew", crew.format(0), ("HuntBoard", "HuntsDocked", "HuntsFlight", "Journal", "RollCall", "CrewJump")),
            ("DorbitCrewReturn", crew.format(1) + "\nDORBIT_INTERCEPT_OK memory=1 contacts=6\nDORBIT_ARCHIVE_OK map=7 slot=0 speech=0",
             ("CrewReturn", "LostMemory", "FirstLight", "DefenseScan", "RemoteReport")),
            ("DorbitMenu", "DORBIT_POINTER pad=0 cursor=1\nDORBIT_CHART_INPUT\nDORBIT_RESET_OK escape=1 expiry=1 confirmed=1 docked=1\nDORBIT_MENU_OK invalid_port=1 guest=1 resumed=1 preflight=1 cockpit=1 chart=1 pad=1 retarget=1",
             ("MainMenu", "Connection", "Preflight", "FirstFlight", "Cockpit", "Quickslots", "SectorChart", "NetworkChart", "NetworkRoute", "Discovery", "Radar", "GuestReset", "ChartDrag")),
            ("DorbitOutpost", "DORBIT_OUTPOST_OK hunter=1 quartermaster=1 credits=17750 revision=4 wave=1 scouts=3 lane=1\n"
             "DORBIT_DEFENSE_OK waves=4 drones=3 exposed=1 victory=15 defeat=1 jam=600",
             ("Engineering", "Utilities", "Assault", "DefenseArrival", "AssaultWave2", "AssaultWave3", "Harbinger",
              "HarbingerBarrier", "HarbingerExposed", "OutpostVictory", "OutpostDefeat")),
        ]
        profiles = set()
        image = bytes(16) + (1920).to_bytes(4, "big") + (1080).to_bytes(4, "big") + bytes(4096)

        def launch(command, **kwargs):
            mode, receipt, shots = stages[self.run_game.call_count - 1]
            if mode in ("DorbitMenu", "DorbitOutpost"):
                self.assertTrue(any(str(arg).startswith("-DorbitJourneyId=") for arg in command))
            if mode == "DorbitOutpost":
                self.assertIn("-DorbitCrew", command)
            self.assertEqual(command[:3], [trial.sys.executable, trial.REPO / "tools/background.py",
                                           self.installed / "Dorbit.exe"])
            self.assertEqual(kwargs, dict(cwd=self.installed, check=True, timeout=600))
            for flag in ("-" + mode, "-unattended", "-NoCrashDialog", "-RenderOffscreen", *trial.FULL_HD):
                self.assertIn(flag, command)
            profile = self.path_arg(command, "-UserDir=")
            self.assertTrue(profile.is_relative_to(self.saved))
            profiles.add(profile)
            log = self.path_arg(command, "-abslog=")
            self.assertEqual(log.parent, profile.parent)
            log.write_text(receipt)
            (profile / "Saved").mkdir(exist_ok=True)
            for shot in shots:
                (profile / "Saved" / f"{shot}.png").write_bytes(image)

        self.run_game.side_effect = launch
        with patch.object(trial.time, "time", return_value=1), patch.object(trial.shutil, "copytree") as tree:
            self.invoke("--installed", self.installed)
        tree.assert_not_called()
        self.assertEqual(self.run_game.call_count, len(stages))
        output, = self.saved.glob("Installed-*")
        profile, = profiles
        self.assertFalse(profile.exists())
        self.assertEqual({p.stem for p in output.glob("*.png")}, {shot for _, _, shots in stages for shot in shots})
        self.assertEqual(before, {p: p.read_bytes() for p in self.installed.rglob("*") if p.is_file()})

    def test_standalone_itself_uses_a_fresh_profile_even_after_failure(self):
        self.run_game.side_effect = TimeoutError
        profiles = set()
        for _ in range(2):
            with self.assertRaises(TimeoutError):
                self.invoke("--installed", self.source)
            command = self.run_game.call_args.args[0]
            self.assertEqual(command[2], self.source / "Dorbit.exe")
            profile = self.path_arg(command, "-UserDir=")
            self.assertFalse(profile.exists())
            profiles.add(profile)
        self.assertEqual(len(profiles), 2)

    def test_default_still_launches_a_clean_copy(self):
        self.run_game.side_effect = TimeoutError
        with self.assertRaises(TimeoutError):
            self.invoke()
        command = self.run_game.call_args.args[0]
        self.assertNotEqual(command[2], self.source / "Dorbit.exe")
        self.assertEqual(command[2], self.run_game.call_args.kwargs["cwd"] / "Dorbit.exe")
        self.assertFalse(any(arg.startswith("-UserDir=") for arg in command[3:]))


class TrialLauncherTest(unittest.TestCase):
    def test_outpost_requires_both_outcomes_and_fresh_full_hd_captures(self):
        start = "DORBIT_OUTPOST_OK hunter=1 quartermaster=1 credits=17750 revision=4 wave=1 scouts=3 lane=3"
        receipt = start + "\nDORBIT_DEFENSE_OK waves=4 drones=3 exposed=1 victory=15 defeat=1 jam=600"
        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.object(trial, "require_assets"), patch.object(trial, "build"), \
                patch.object(trial, "engine_dir", return_value=Path("Engine")), \
                patch.object(trial.sys, "argv", ["trial.py", "check", "--outpost"]), \
                patch.object(trial.time, "time", return_value=42), patch.object(trial.time, "time_ns") as clock:
            def launch(*args, timeout):
                self.assertEqual(args[1], ROOT / "tools/background.py")
                self.assertEqual(timeout, 300)
                for flag in ("-game", "-DorbitCrew", "-DorbitOutpost", "-unattended", "-RenderOffscreen",
                             "-ResX=1920", "-ResY=1080", f"-DorbitJourneyId={clock.return_value}"):
                    self.assertIn(flag, args)
                self.assertNotIn("-FlightServer=", str(args))
                log = Path(next(arg[8:] for arg in args if str(arg).startswith("-abslog=")))
                log.write_text(result)

            with patch.object(trial, "run", side_effect=launch), patch("builtins.print"):
                bad = ["", start, receipt.splitlines()[1]]
                for field in ("hunter=1", "quartermaster=1", "scouts=3", "lane=3", "waves=4",
                              "drones=3", "exposed=1", "victory=15", "defeat=1", "jam=600"):
                    bad.append(receipt.replace(field, field + "0"))
                for run_id, result in enumerate(bad, 1):
                    clock.return_value = run_id
                    with self.subTest(receipt=result), self.assertRaisesRegex(SystemExit, "Outpost flight"):
                        trial.main()
                result = receipt
                full_hd = bytes(16) + struct.pack(">II", 1920, 1080) + bytes(4096)
                for run_id, name in enumerate(("Engineering", "Utilities", "Assault", "DefenseArrival", "AssaultWave2",
                                               "AssaultWave3", "Harbinger", "HarbingerBarrier", "HarbingerExposed",
                                               "OutpostVictory", "OutpostDefeat"), 20):
                    clock.return_value = run_id
                    with self.assertRaisesRegex(SystemExit, name):
                        trial.main()
                    (Path(work) / f"{name}.png").write_bytes(full_hd)
                assault = Path(work) / "OutpostDefeat.png"
                trial.os.utime(assault, (1, 1))
                clock.return_value = 31
                with self.assertRaisesRegex(SystemExit, "stale image"):
                    trial.main()
                assault.write_bytes(bytes(4096))
                clock.return_value = 32
                with self.assertRaisesRegex(SystemExit, "1920 x 1080"):
                    trial.main()
                assault.write_bytes(full_hd)
                clock.return_value = 33
                trial.main()
                with self.assertRaises(FileExistsError):
                    trial.main()

    def test_menu_requires_isolated_launch_receipt_and_all_captures(self):
        receipt = "DORBIT_POINTER pad=0 cursor=1\nDORBIT_CHART_INPUT\nDORBIT_RESET_OK escape=1 expiry=1 confirmed=1 docked=1\nDORBIT_MENU_OK invalid_port=1 guest=1 resumed=1 preflight=1 cockpit=1 chart=1 pad=1 retarget=1"
        with patch.object(trial, "require_assets"), patch.object(trial, "build"), \
                patch.object(trial, "engine_dir", return_value=Path("Engine")), \
                patch.object(trial, "editor_job", return_value=receipt) as editor, \
                patch.object(trial, "check_images") as images, \
                patch.object(trial.time, "time_ns", return_value=123), patch.object(trial.time, "time", return_value=42), \
                patch.object(trial.sys, "argv", ["trial.py", "check", "--menu"]):
            trial.main()
            self.assertIn("-game", editor.call_args.args)
            self.assertIn("-DorbitMenu", editor.call_args.args)
            self.assertIn("-DorbitJourneyId=123", editor.call_args.args)
            images.assert_any_call(trial.SAVED, (
                "MainMenu.png", "Connection.png", "Preflight.png", "FirstFlight.png",
                "Cockpit.png", "Quickslots.png", "SectorChart.png", "NetworkChart.png", "NetworkRoute.png", "Discovery.png", "Radar.png"), 42, None)
            images.assert_any_call(trial.SAVED, ("GuestReset.png", "ChartDrag.png"), 42, None)
            for bad in ("", receipt.replace("guest=1", "guest=0"), receipt.replace("chart=1", "chart=10"),
                        receipt.replace("expiry=1", "expiry=0"), receipt.replace("pad=0", "pad=1")):
                editor.return_value = bad
                with self.assertRaisesRegex(SystemExit, "Main menu"):
                    trial.main()

    def test_menu_session_drives_an_isolated_private_desktop_without_direct_join(self):
        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.object(trial, "require_assets"), patch.object(trial, "build"), \
                patch.object(trial, "engine_dir", return_value=Path("Engine")), \
                patch.object(trial.time, "time_ns", side_effect=range(100, 110)), \
                patch.object(trial.time, "time", return_value=42):
            file = Path(work) / "synthetic.pilot.json"
            file.write_text('{"id":"testpilot","token":"dummysecret"}')
            other = Path(work) / "other.pilot.json"
            other.write_text('{"id":"otherpilot","token":"othersecret"}')
            profiles, guests = set(), set()

            def launch(*args, timeout):
                self.assertEqual(args[1], ROOT / "tools/background.py")
                self.assertEqual(timeout, 300)
                for flag in ("-game", "-unattended", "-RenderOffscreen", "-nosound",
                             "-DorbitSession=" + mode, "-DorbitSessionPort=8118"):
                    self.assertIn(flag, args)
                for private in ("-FlightServer", "-DorbitMenu", "-DorbitIssued", "-DorbitPairTest",
                                str(file), "testpilot", "dummysecret", str(other), "otherpilot", "othersecret"):
                    self.assertNotIn(private, " ".join(map(str, args)))
                profile = Path(next(arg[9:] for arg in args if str(arg).startswith("-UserDir=")))
                self.assertTrue(profile.is_dir())
                profiles.add(profile)
                guest = next(arg for arg in args if str(arg).startswith("-DorbitJourneyId="))
                if mode in ("trade", "rejoin"):
                    for flag in trial.FULL_HD:
                        self.assertIn(flag, args)
                    shots = ("Trade.png", "TradePreflight.png") if mode == "trade" else ("RejoinM2.png", "RejoinM1.png")
                    for shot in shots:
                        (profile / shot).write_bytes(bytes(16) + struct.pack(">II", 1920, 1080) + bytes(4096))
                self.assertRegex(guest, r"^-DorbitJourneyId=[1-9][0-9]*$")
                guests.add(guest)
                log = Path(next(arg[8:] for arg in args if str(arg).startswith("-abslog=")))
                self.assertTrue(log.match(f"Session-{mode}-*.log"))
                log.write_text("".join(f"LogMenuSession: Display: DORBIT_SESSION_{s}\n"
                                       for s in ["PARKED", *outcome, "RESUMED_OK"]))

            pilots = {"DORBIT_PILOT_FILE": str(file), "DORBIT_TRADE_PILOT_FILE": str(other)}
            with patch.dict(trial.os.environ, pilots), patch.object(trial, "run", side_effect=launch):
                for mode, outcome in [("accepted", ["ACCEPTED", "DISCONNECTED"]), ("rejected", ["REJECTED"]),
                                      ("lost", ["LOST_JOINED", "LOST"]),
                                      ("rejoin", ["PURCHASED", "M2_LOCK", "DISCONNECTED", "M1_HELD",
                                                  "M1_FLYING", "DISCONNECTED"]),
                                      ("trade", ["INVITE_CANCELLED", "OFFER_CANCELLED", "BERTH_JOINED",
                                                 "BERTH_RECONFIRMED", "BERTH_CANCELLED", "BERTH_ACCEPTED",
                                                 "BERTH_PARTNER_LEFT", "DISCONNECTED"])]:
                    with patch.object(trial.sys, "argv", ["trial.py", "check", "--session", mode, "--endpoint", "127.0.0.1:8118"]):
                        trial.main()
                    self.assertFalse(any(profile.exists() for profile in profiles))
            self.assertEqual(len(profiles), 5)
            self.assertEqual(len(guests), 5)
            self.assertTrue((Path(work) / "RejoinM2.png").is_file())
            self.assertTrue((Path(work) / "RejoinM1.png").is_file())
            self.assertTrue((Path(work) / "Trade.png").is_file())
            self.assertTrue((Path(work) / "TradePreflight.png").is_file())

    def test_rejoin_session_requires_both_flights_in_order_and_fresh_captures(self):
        receipts = "PARKED PURCHASED M2_LOCK DISCONNECTED M1_HELD M1_FLYING DISCONNECTED RESUMED_OK".split()

        def log(events):
            return "".join(f"LogMenuSession: Display: DORBIT_SESSION_{event}\n" for event in events)

        for i in range(len(receipts)):
            without = receipts[:i] + receipts[i + 1:]
            repeated = receipts[:i] + [receipts[i]] + receipts[i:]
            for change in (without, repeated):
                with self.assertRaisesRegex(SystemExit, "receipts"):
                    trial.check_session_receipts(log(change), "rejoin")
        swapped = receipts.copy()
        swapped[4], swapped[5] = swapped[5], swapped[4]
        with self.assertRaisesRegex(SystemExit, "receipts"):
            trial.check_session_receipts(log(swapped), "rejoin")

        def launch(*args, **kwargs):
            profile = Path(next(arg[9:] for arg in args if str(arg).startswith("-UserDir=")))
            capture = bytes(16) + struct.pack(">II", 1920, 1080) + bytes(4096)
            (profile / "RejoinM2.png").write_bytes(capture)
            if stale:
                old = profile / "RejoinM1.png"
                old.write_bytes(capture)
                trial.os.utime(old, (1, 1))
            return log(receipts)

        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.dict(trial.os.environ, {"DORBIT_PILOT_FILE": str(Path(__file__).resolve())}, clear=True), \
                patch.object(trial, "require_assets"), patch.object(trial, "build"), \
                patch.object(trial, "editor_job", side_effect=launch), patch.object(trial.time, "time", return_value=42):
            (Path(work) / "RejoinM1.png").write_bytes(bytes(16) + struct.pack(">II", 1920, 1080) + bytes(4096))
            for stale in (False, True):
                with self.subTest(stale=stale), self.assertRaisesRegex(SystemExit, "Missing or stale image.*RejoinM1"):
                    trial.check_session(Path("Engine"), "127.0.0.1:7777", "rejoin")

    def test_trade_session_requires_distinct_files_and_both_cancellations(self):
        primary = str(Path(__file__).resolve())
        with patch.dict(trial.os.environ, {"DORBIT_PILOT_FILE": primary}), patch.object(trial, "require_assets"), \
                patch.object(trial, "build") as build, patch.object(trial, "editor_job") as editor:
            for other in ("", "relative.json", primary, primary + ".absent"):
                trial.os.environ["DORBIT_TRADE_PILOT_FILE"] = other
                with self.assertRaisesRegex(SystemExit, "DORBIT_TRADE_PILOT_FILE"):
                    trial.check_session(Path("Engine"), "127.0.0.1:7777", "trade")
            build.assert_not_called()
            trial.os.environ["DORBIT_TRADE_PILOT_FILE"] = str(SPEC.origin)
            receipts = ["PARKED", "INVITE_CANCELLED", "OFFER_CANCELLED", "BERTH_JOINED", "BERTH_RECONFIRMED",
                        "BERTH_CANCELLED", "BERTH_ACCEPTED", "BERTH_PARTNER_LEFT", "DISCONNECTED", "RESUMED_OK"]
            for missing in receipts[1:-1]:
                editor.return_value = "".join(f"LogMenuSession: Display: DORBIT_SESSION_{s}\n"
                                              for s in receipts if s != missing)
                with self.assertRaisesRegex(SystemExit, "receipts"):
                    trial.check_session(Path("Engine"), "127.0.0.1:7777", "trade")

    def test_menu_session_rejects_missing_or_inconsistent_outcomes(self):
        with patch.dict(trial.os.environ, {"DORBIT_PILOT_FILE": str(Path(__file__).resolve())}), \
                patch.object(trial, "require_assets"), patch.object(trial, "build"), patch.object(trial, "editor_job") as editor:
            for mode, receipts in [
                ("accepted", "PARKED ACCEPTED RESUMED_OK"),
                ("accepted", "PARKED ACCEPTED DISCONNECTED"),
                ("rejected", "PARKED RESUMED_OK"),
                ("rejected", "PARKED REJECTED RESUMED_OK Joined as pilot"),
                ("lost", "PARKED LOST RESUMED_OK"),
                ("lost", "PARKED LOST_JOINED DISCONNECTED RESUMED_OK"),
                ("lost", "PARKED LOST LOST_JOINED RESUMED_OK"),
                ("lost", "PARKED LOST_JOINED LOST LOST RESUMED_OK"),
            ]:
                editor.return_value = "".join(f"LogMenuSession: Display: DORBIT_SESSION_{s}\n"
                                              for s in receipts.split() if s.isupper())
                if "Joined as pilot" in receipts:
                    editor.return_value += "Joined as pilot 7\n"
                with self.assertRaisesRegex(SystemExit, "receipts"):
                    trial.check_session(Path("Engine"), "127.0.0.1:7777", mode)
        with tempfile.TemporaryDirectory() as work:
            log = Path(work) / "session.log"
            log.write_text("LogMenuSession: Error: Menu session timed out\n")
            with self.assertRaisesRegex(SystemExit, "Errors"):
                trial.checked_log(log)

    def test_menu_session_only_accepts_check_and_excludes_other_probes(self):
        with patch.object(trial, "engine_dir") as engine, patch.object(trial.sys, "stderr"):
            for task, extra in [("play", []), ("check", ["--menu"]), ("check", ["--issued", "accepted"])]:
                with patch.object(trial.sys, "argv", ["trial.py", task, "--session", "accepted", *extra]), \
                        self.assertRaises(SystemExit):
                    trial.main()
            engine.assert_not_called()

    def test_issued_editor_job_uses_private_desktop_and_isolated_audio(self):
        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.object(trial, "require_assets"), patch.object(trial, "build"), \
                patch.object(trial, "engine_dir", return_value=Path("Engine")):
            file = Path(work) / "synthetic.pilot.json"
            file.touch()
            profiles = []

            def launch(*args, timeout):
                self.assertEqual(args[1], ROOT / "tools/background.py")
                self.assertEqual(timeout, 300)
                self.assertIn("-game", args)
                self.assertIn("-unattended", args)
                self.assertIn("-RenderOffscreen", args)
                self.assertIn("-FlightServer=127.0.0.1:8123", args)
                self.assertNotIn(str(file), str(args))
                profile = Path(next(arg[9:] for arg in args if str(arg).startswith("-UserDir=")))
                self.assertTrue(profile.is_dir())
                self.assertNotIn(profile, profiles)
                profiles.append(profile)
                self.assertIn("-DorbitIssued=" + mode, args)
                self.assertEqual("-DeterministicAudio" in args, mode == "accepted")
                self.assertEqual("-nosound" in args, mode == "rejected")
                log = Path(next(arg[8:] for arg in args if str(arg).startswith("-abslog=")))
                log.write_text("".join(f"LogIssuedFlight: Display: DORBIT_ISSUED_{s}\n" for s in receipts))

            with patch.dict(trial.os.environ, {"DORBIT_PILOT_FILE": str(file)}), patch.object(trial, "run", side_effect=launch):
                for mode, receipts in [
                    ("accepted", ["DOCK ack=1", "REJOIN ack=4", "CLICK", "LASER", "DAMAGE", "DRIVE", "BELL", "SPACE", "MUSIC", "THREAT", "MUTED", "VOICE", "ACCEPTED_OK"]),
                    ("rejected", ["CLOSED", "CLOSED", "REJECTED_OK"]),
                ]:
                    with patch.object(trial.sys, "argv", ["trial.py", "check", "--issued", mode, "--endpoint", "127.0.0.1:8123"]):
                        trial.main()
                    self.assertFalse(profiles[-1].exists())

    def test_issued_requires_loopback_and_an_explicit_file_before_build(self):
        with patch.object(trial, "require_assets"), patch.object(trial, "build") as build, \
                patch.object(trial, "editor_job") as editor, patch.dict(trial.os.environ, {"DORBIT_PILOT_FILE": __file__}):
            for endpoint in ("localhost:1", "192.0.2.1:7777", "127.0.0.1:0", "127.0.0.1:65536", "127.0.0.1:1 -other"):
                for probe in (trial.check_issued, trial.check_session):
                    with self.assertRaisesRegex(SystemExit, "127"):
                        probe(Path("Engine"), endpoint, "accepted")
            for file in ("", "relative.pilot.json", __file__ + ".absent"):
                trial.os.environ["DORBIT_PILOT_FILE"] = file
                for probe in (trial.check_issued, trial.check_session):
                    with self.assertRaisesRegex(SystemExit, "DORBIT_PILOT_FILE") as error:
                        probe(Path("Engine"), "127.0.0.1:7777", "rejected")
                    if file:
                        self.assertNotIn(file, str(error.exception))
            build.assert_not_called()
            editor.assert_not_called()

    def test_issued_requires_ordered_complete_receipts(self):
        closed = "LogIssuedFlight: Display: DORBIT_ISSUED_CLOSED\n"
        rejected = "LogIssuedFlight: Display: DORBIT_ISSUED_REJECTED_OK\n"
        with patch.dict(trial.os.environ, {"DORBIT_PILOT_FILE": str(Path(__file__).resolve())}), \
                patch.object(trial, "require_assets"), patch.object(trial, "build"), patch.object(trial, "editor_job") as editor:
            for mode, log in [("accepted", "LogIssuedFlight: Display: DORBIT_ISSUED_ACCEPTED_OK"),
                              ("accepted", closed * 2 + rejected), ("rejected", ""), ("rejected", closed + rejected),
                              ("rejected", closed + rejected + closed), ("rejected", closed * 2 + rejected + "Joined as pilot 7")]:
                editor.return_value = log
                with self.assertRaisesRegex(SystemExit, "receipts"):
                    trial.check_issued(Path("Engine"), "127.0.0.1:7777", mode)

    def test_journey_uses_one_fresh_guest_for_both_editor_launches(self):
        def stages(launch, captures):
            self.assertEqual(captures, trial.SAVED)
            launch("DorbitJourney")
            launch("DorbitReturn")

        with patch.object(trial, "require_assets"), patch.object(trial, "build"), \
                patch.object(trial, "editor_job") as editor, \
                patch.object(trial, "check_journey", side_effect=stages), \
                patch.object(trial.time, "time_ns", side_effect=[100, 200]):
            for run_id in (100, 200):
                trial.check_editor_journey(Path("Engine"))
                for call, mode in zip(editor.call_args_list, ("DorbitJourney", "DorbitReturn"), strict=True):
                    self.assertIn("-game", call.args)
                    self.assertIn("-" + mode, call.args)
                    self.assertIn(f"-DorbitJourneyId={run_id}", call.args)
                editor.reset_mock()

    def test_motion_records_only_the_return_route_and_requires_all_five_clips(self):
        def stages(launch, captures):
            launch("DorbitJourney")
            launch("DorbitReturn")

        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.object(trial, "require_assets"), patch.object(trial, "build"), \
                patch.object(trial, "editor_job") as editor, patch.object(trial, "check_capture") as capture, \
                patch.object(trial, "check_journey", side_effect=stages), patch.object(trial.time, "time_ns", return_value=7):
            trial.check_editor_journey(Path("Engine"), route_motion=True)
            first, second = editor.call_args_list
            self.assertNotIn("-DorbitRouteMotion=7", first.args)
            self.assertIn("-DorbitRouteMotion=7", second.args)
            self.assertEqual([call.args[0] for call in capture.call_args_list],
                             [Path(work) / "Route-7" / f"Frame-{i:03d}.png" for i in range(150)])
            with self.assertRaises(FileExistsError):
                trial.check_editor_journey(Path("Engine"), route_motion=True)

    def test_journey_rejects_bad_restart_receipts(self):
        first = "DORBIT_UPGRADE_OK returning=0 credits=177 rounds=9906 revision=20"
        resumed = first.replace("returning=0", "returning=1")
        route = resumed + "\nDORBIT_ROUTES_OK jumps=7 map=0\nDORBIT_ARENA_OK map=4 wave=1 active=3 cruise_blocked=keyboard,pad"
        with patch.object(trial, "check_capture") as capture:
            trial.check_journey(lambda mode: first if mode == "DorbitJourney" else route, trial.SAVED)
            self.assertEqual(capture.call_count, 14)
            for bad in (resumed, route.replace("177", "178"), route.replace("9906", "9908"),
                        route.replace("wave=1", "wave=2"), route.replace("active=3", "active=30"),
                        route.replace("map=0", "map=01"), route.replace("returning=1", "returning=0")):
                with self.subTest(receipt=bad), self.assertRaises(SystemExit):
                    trial.check_journey(lambda mode: first if mode == "DorbitJourney" else bad, trial.SAVED)

    def test_map_play_defaults_to_full_hd_with_optional_small_window(self):
        with patch.object(trial, "engine_dir", return_value=Path("Engine")), \
                patch.object(trial, "require_assets"), patch.object(trial, "run") as run:
            for args, display in [
                ([], ("-fullscreen", "-ResX=1920", "-ResY=1080")),
                (["--small"], ("-windowed", "-ResX=1152", "-ResY=648")),
            ]:
                with patch.object(trial.sys, "argv", ["trial.py", "play", *args]):
                    trial.main()
                self.assertEqual(run.call_args.args[3:6], display)

    def test_incomplete_assets(self):
        with tempfile.TemporaryDirectory() as folder:
            assets = Path(folder)
            marker = assets / ".ready"
            with patch.multiple(trial, TRIAL=assets, READY=marker), \
                    patch.object(trial.radio_bank, "console_ready", return_value=True) as console_ready, \
                    patch.object(trial.radio_bank, "fonts_ready", return_value=True) as fonts_ready, \
                    patch.object(trial.radio_bank, "ready", return_value=True) as radio_ready:
                (assets / "Outpost.uasset").touch()
                with self.assertRaises(SystemExit):
                    trial.require_assets()
                files = ["Outpost.uasset", "Waymark.uasset", "M_ConsoleShip.uasset", "M_ConsoleReflection.uasset", "M_Vent.uasset", "M_Solid_BasaltWedge.uasset",
                         "M_ShieldCell.uasset", "M_Strike.uasset", "M_Tracer.uasset", "M_BlastSpark.uasset", "M_Spall.uasset",
                         "HullFin.uasset", "HullWedge.uasset", "HullKeel.uasset", "M_Hangar.uasset", "LiftSector.uasset",
                         "Pinhole.uasset", "Custodian.uasset", "Wisp.uasset", "M_AlienDrive.uasset",
                         "M_RocketWake.uasset", "ChartM1.uasset", "ChartM2.uasset", "ChartM3.uasset",
                         "ChartM4.uasset", "ChartM5.uasset", "ChartVG.uasset", "ChartKG.uasset", "ChartSG.uasset", "HudWaymark.uasset",
                         "HudPulse4.uasset", "HudRocket6.uasset"]
                marker.write_text(json.dumps(files))
                for name in files[2:]:
                    (assets / name).touch()
                (assets / "Data").mkdir()
                (assets / "Data/collision.json").touch()
                with self.assertRaises(SystemExit):
                    trial.require_assets()
                (assets / "Waymark.uasset").touch()
                with self.assertRaises(SystemExit):
                    trial.require_assets()
                (assets / "Data/map1.json").touch()
                trial.require_assets()
                console_ready.return_value = False
                with self.assertRaisesRegex(SystemExit, "prepare"):
                    trial.require_assets()
                console_ready.return_value = True
                fonts_ready.return_value = False
                with self.assertRaisesRegex(SystemExit, "prepare"):
                    trial.require_assets()
                fonts_ready.return_value = True
                radio_ready.return_value = False
                with self.assertRaisesRegex(SystemExit, "prepare"):
                    trial.require_assets()
                radio_ready.return_value = True
                # Reject a complete manifest produced before the new effects.
                for missing in files[2:]:
                    with self.subTest(missing=missing):
                        marker.write_text(json.dumps([name for name in files if name != missing]))
                        with self.assertRaisesRegex(SystemExit, "prepare"):
                            trial.require_assets()

    def test_successful_flight_still_rejects_material_fallback(self):
        with tempfile.TemporaryDirectory() as folder:
            saved = Path(folder)
            (saved / "Flight-123.log").write_text(
                "LogMaterial: Warning: M_Spall missing usage flag Nanite!\n"
                "LogFlightTrial: Display: DORBIT_TRIAL_SMOKE_OK\n", encoding="utf-8")
            with patch.object(trial, "SAVED", saved), patch.object(trial.time, "time_ns", return_value=123), \
                    patch.object(trial, "run"), self.assertRaisesRegex(SystemExit, "Errors in"):
                trial.editor_job(Path("Engine"), "Flight", "-game")

    @unittest.skipUnless(sys.platform == "win32", "Windows private desktop")
    def test_timeout_closes_private_desktop_job(self):
        import _winapi

        with tempfile.TemporaryDirectory() as folder:
            marker = Path(folder) / "child.pid"
            child = ("import os, pathlib, sys, time; "
                     "pathlib.Path(sys.argv[1]).write_text(str(os.getpid())); time.sleep(30)")
            with subprocess.Popen([sys.executable, ROOT / "tools/background.py", sys.executable,
                                   "-c", child, marker], stdout=subprocess.DEVNULL,
                                  stderr=subprocess.DEVNULL) as wrapper:
                try:
                    deadline = time.monotonic() + 15
                    while not marker.exists() or not marker.stat().st_size:
                        self.assertIsNone(wrapper.poll())
                        self.assertLess(time.monotonic(), deadline)
                        time.sleep(.05)
                    handle = _winapi.OpenProcess(0x00100000, False, int(marker.read_text()))  # SYNCHRONIZE
                    try:
                        self.assertEqual(_winapi.WaitForSingleObject(handle, 0), _winapi.WAIT_TIMEOUT)
                        wrapper.kill()
                        self.assertEqual(_winapi.WaitForSingleObject(handle, 5000), 0)
                    finally:
                        _winapi.CloseHandle(handle)
                finally:
                    if wrapper.poll() is None:
                        wrapper.kill()

    def test_motion_rejects_input_errors_even_with_a_completion_receipt(self):
        with tempfile.TemporaryDirectory() as folder:
            log = Path(folder) / "BlastMotion.log"
            log.write_text("LogEnhancedInput: Error: [AppendTagsToInputMode] Null player input\n"
                           "DORBIT_BLAST_OK frames=390 hud=1\n", encoding="utf-8")
            with self.assertRaisesRegex(SystemExit, "Errors in"):
                trial.checked_log(log)

    def test_pair_reports_link_errors(self):
        with tempfile.TemporaryDirectory() as folder:
            log = Path(folder) / "Player.log"
            log.write_text("LogFlightLink: Error: Link loss reset the camera", encoding="utf-8")
            with self.assertRaisesRegex(SystemExit, "Errors in"):
                trial.checked_log(log)

    def test_packaged_timeout_reports_exact_inner_binary_only_before_startup(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            game = root / trial.GAME_EXE
            game.parent.mkdir(parents=True)
            game.write_bytes(b"abc")
            log = root / "PackagedFlight-123.log"
            for started in (False, True):
                if started:
                    log.write_text("LogInit: started")
                with patch.multiple(trial, WINDOWS=root, SAVED=root), patch.object(trial, "require_package"), \
                        patch.object(trial.time, "time_ns", return_value=123), \
                        patch.object(trial.sys, "stderr", new_callable=io.StringIO) as errors, \
                        patch.object(trial.subprocess, "run", side_effect=trial.subprocess.TimeoutExpired([], 600)) as run, \
                        self.assertRaises(trial.subprocess.TimeoutExpired):
                    trial.check_package()
                self.assertEqual(run.call_args.args[0][1], ROOT / "tools/background.py")
                self.assertEqual(run.call_args.args[0][2], run.call_args.kwargs["cwd"] / "Dorbit.exe")
                self.assertEqual(run.call_args.kwargs["timeout"], 600)
                if started:
                    self.assertEqual(errors.getvalue(), "")
                else:
                    self.assertIn(str(trial.GAME_EXE), errors.getvalue())
                    self.assertIn("ba7816bf8f01cfea414140de5dae2223", errors.getvalue())

    def test_pair_without_a_wingman_log_fails_before_player_or_traffic(self):
        with tempfile.TemporaryDirectory() as folder, \
                patch.object(trial.time, "time_ns", side_effect=[1, 2]), \
                patch.object(trial, "SAVED", Path(folder)), patch.object(trial, "require_package"), \
                patch.object(trial, "diagnose_startup") as diagnose, patch.object(trial.subprocess, "Popen") as start:
            start.return_value.poll.return_value = 1
            for pilots in (2, 10):
                with self.assertRaisesRegex(SystemExit, "Wingman"):
                    trial.fly_pair("127.0.0.1:7777", True, pilots)
                self.assertEqual(diagnose.call_args.args[1].name, "Wingman.log")
            self.assertEqual(start.call_count, 2)
            self.assertEqual(diagnose.call_count, 2)

    def test_sign_package_requires_complete_build_and_explicit_certificate(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            tool = root / "Windows Kits/10/bin/10.0.26100.0/x64/signtool.exe"
            tool.parent.mkdir(parents=True)
            tool.touch()
            cert = "2" * 40
            with patch.dict(trial.os.environ, {"ProgramFiles(x86)": folder}), \
                    patch.object(trial, "WINDOWS", root), patch.object(trial, "run") as run, \
                    patch.object(trial.sys, "argv", ["trial.py", "sign-package", "--certificate", cert]):
                with self.assertRaisesRegex(SystemExit, "Missing"):
                    trial.main()
                game = root / "Dorbit/Binaries/Win64/Dorbit.exe"
                launcher = root / "Dorbit.exe"
                for path in [launcher, game, *(root / f"Dorbit/Content/Paks/Dorbit-Windows.{ext}"
                                               for ext in ("pak", "ucas", "utoc"))]:
                    path.parent.mkdir(parents=True, exist_ok=True)
                    path.write_bytes(b"test")
                for invalid in (None, "z" * 40):
                    with self.assertRaisesRegex(SystemExit, "thumbprint"):
                        trial.sign_package(invalid)
                run.assert_not_called()
                trial.main()
                self.assertEqual([call.args for call in run.call_args_list], [
                    (tool, "sign", "/s", "My", "/sha1", cert, "/fd", "SHA256", game, launcher),
                    (tool, "verify", "/pa", game),
                    (tool, "verify", "/pa", launcher),
                ])

    def test_signing_requires_explicit_certificate(self):
        with patch.object(trial, "run") as run:
            for value in (None, "", "a" * 39, "g" * 40, "../anything"):
                with self.assertRaises(SystemExit):
                    trial.sign_modules(value)
            run.assert_not_called()

    def test_signing_targets_and_verifies_only_project_modules(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            tool = root / "Windows Kits/10/bin/10.0.26100.0/x64/signtool.exe"
            tool.parent.mkdir(parents=True)
            tool.touch()
            modules = root / "Binaries/Win64"
            modules.mkdir(parents=True)
            files = [modules / f"UnrealEditor-{name}.dll" for name in ("Dorbit", "DorbitEditor")]
            (modules / "Unrelated.dll").touch()
            cert = "1" * 40
            with patch.dict(trial.os.environ, {"ProgramFiles(x86)": folder}), \
                    patch.object(trial, "PROJECT", root), patch.object(trial, "run") as run:
                with self.assertRaises(SystemExit):
                    trial.sign_modules(cert)
                run.assert_not_called()
                for file in files:
                    file.touch()
                trial.sign_modules(cert)
                self.assertEqual([call.args for call in run.call_args_list], [
                    (tool, "sign", "/s", "My", "/sha1", cert, "/fd", "SHA256", *files),
                    (tool, "verify", "/pa", files[0]),
                    (tool, "verify", "/pa", files[1]),
                ])
