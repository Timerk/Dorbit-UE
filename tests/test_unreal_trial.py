"""Check the UE trial launcher without requiring a Windows SDK or signing key."""
import importlib.util
import io
import json
from pathlib import Path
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


class TrialLauncherTest(unittest.TestCase):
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
                    ("accepted", ["DOCK ack=1", "REJOIN ack=4", "CLICK", "LASER", "DAMAGE", "ACCEPTED_OK"]),
                    ("rejected", ["CLOSED", "CLOSED", "REJECTED_OK"]),
                ]:
                    with patch.object(trial.sys, "argv", ["trial.py", "check", "--issued", mode, "--endpoint", "127.0.0.1:8123"]):
                        trial.main()
                    self.assertFalse(profiles[-1].exists())

    def test_issued_requires_loopback_and_an_explicit_file_before_build(self):
        with patch.object(trial, "require_assets"), patch.object(trial, "build") as build, \
                patch.object(trial, "editor_job") as editor, patch.dict(trial.os.environ, {"DORBIT_PILOT_FILE": __file__}):
            for endpoint in ("localhost:1", "192.0.2.1:7777", "127.0.0.1:0", "127.0.0.1:65536", "127.0.0.1:1 -other"):
                with self.assertRaisesRegex(SystemExit, "127"):
                    trial.check_issued(Path("Engine"), endpoint, "accepted")
            for file in ("", "relative.pilot.json", __file__ + ".absent"):
                trial.os.environ["DORBIT_PILOT_FILE"] = file
                with self.assertRaisesRegex(SystemExit, "DORBIT_PILOT_FILE") as error:
                    trial.check_issued(Path("Engine"), "127.0.0.1:7777", "rejected")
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

    def test_journey_rejects_bad_restart_receipts(self):
        first = "DORBIT_UPGRADE_OK returning=0 credits=177 rounds=9906 revision=20"
        resumed = first.replace("returning=0", "returning=1")
        route = resumed + "\nDORBIT_ROUTES_OK jumps=7 map=0\nDORBIT_ARENA_OK map=4 wave=1 active=3"
        with patch.object(trial, "check_capture") as capture:
            trial.check_journey(lambda mode: first if mode == "DorbitJourney" else route, trial.SAVED)
            self.assertEqual(capture.call_count, 12)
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
            with patch.multiple(trial, TRIAL=assets, READY=marker):
                (assets / "Outpost.uasset").touch()
                with self.assertRaises(SystemExit):
                    trial.require_assets()
                files = ["Outpost.uasset", "Waymark.uasset", "M_Vent.uasset", "M_Solid_BasaltWedge.uasset",
                         "M_ShieldCell.uasset", "M_Strike.uasset", "M_Tracer.uasset", "M_Spall.uasset",
                         "HullFin.uasset", "HullWedge.uasset", "HullKeel.uasset"]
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
