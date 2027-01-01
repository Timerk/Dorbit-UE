"""Test the workstation scheduler and editor contracts without using the live FIFO."""
import io
import json
import os
import re
from pathlib import Path
import struct
import sys
import tempfile
import threading
import unittest
from unittest.mock import patch

from tools import trial_wave as wave
from Unreal import quick_checks, trial


class QuickCheckTests(unittest.TestCase):
    def test_logic_never_loads_engine_or_assets(self):
        with patch("sys.argv", ["trial.py", "check", "--logic"]), patch.object(quick_checks, "logic") as run, \
                patch.object(trial, "engine_dir") as engine, patch.object(trial, "require_assets") as assets:
            trial.main()
            run.assert_called_once_with()
            engine.assert_not_called()
            assets.assert_not_called()

    def test_cli_and_full_check(self):
        with patch.object(trial, "engine_dir", return_value="engine"), \
                patch.object(trial, "check_headless") as headless, patch.object(trial, "editor_job") as editor, \
                patch.object(trial, "check_flight") as flight, patch("sys.stderr", io.StringIO()):
            for args in (["play", "--preview"], ["check", "--logic", "--menu"],
                         ["check", "--headless", "--menu-pages", "Cargo"], ["check-package", "--logic"],
                         ["check", "--menu-pages", "Shipyard", "Shipyard"], ["check", "--menu-pages", "../x"]):
                with patch("sys.argv", ["trial.py", *args]), self.assertRaises(SystemExit):
                    trial.main()
            with patch("sys.argv", ["trial.py", "check", "--headless"]):
                trial.main()
            headless.assert_called_once_with("engine")
            editor.assert_not_called()
            trial.check("engine")
            self.assertEqual(headless.call_count, 2)
            self.assertIn("-DorbitSmoke", editor.call_args.args)
            flight.assert_called_once()

    def test_headless_requires_complete_successful_report(self):
        with tempfile.TemporaryDirectory() as work, patch.object(trial, "SAVED", Path(work)), \
                patch.object(trial, "build"), patch.object(trial, "require_assets"), \
                patch.object(trial.time, "time_ns", return_value=42), patch.object(trial, "editor_job") as run:
            report = Path(work) / "Tests-42"
            report.mkdir()
            (report / "index.json").write_text('{"failed":0,"tests":[]}')
            with self.assertRaisesRegex(SystemExit, "Missing or failed"):
                trial.check_headless("engine")
            self.assertIn("-nullrhi", run.call_args.args)
            run.assert_called_once()
            # Simulate the editor's complete report as new flight tests are registered.
            registration = re.compile(r'IMPLEMENT_SIMPLE_AUTOMATION_TEST\(\w+,\s*"(Dorbit\.[^"]+)"')
            paths = [name for source in (trial.PROJECT / "Source").rglob("*.cpp")
                     for name in registration.findall(source.read_text(encoding="utf-8-sig"))]
            results = {"failed": 0, "tests": [{"state": "Success", "fullTestPath": name} for name in paths]}
            (report / "index.json").write_text(json.dumps(results))
            trial.check_headless("engine")
            incomplete = [test for test in results["tests"] if test["fullTestPath"] != "Dorbit.Flight.Replay"]
            (report / "index.json").write_text(json.dumps(dict(results, tests=incomplete)))
            with self.assertRaisesRegex(SystemExit, "Dorbit.Flight.Replay"):
                trial.check_headless("engine")
            results["failed"] = 1
            (report / "index.json").write_text(json.dumps(results))
            with self.assertRaisesRegex(SystemExit, "Missing or failed"):
                trial.check_headless("engine")

    def test_batch_checks_all_pages_in_one_process(self):
        def launch(engine, name, *args, **kwargs):
            self.assertIn("-DorbitPages=Extras+Lasers", args)
            self.assertIn("-DorbitMenuPreview=12", args)
            self.assertIn(trial.PAIR_GRAPHICS, args)
            self.assertNotIn("-nullrhi", args)
            self.assertEqual(kwargs["timeout"], 300)
            for i, page in enumerate(("Extras", "Lasers")):
                data = b"\x89PNG\r\n\x1a\n" + bytes(8) + struct.pack(">II", 1280, 720)
                if i and fault == "missing":
                    continue
                path = trial.SAVED / "Preview-12" / (page + ".png")
                path.write_bytes(data + bytes(4096 + (0 if fault == "duplicate" else i)) + b"IEND\xaeB\x60\x82")
            return {"receipt": "", "map": "LogMapOne: Display: Map One:\nDORBIT_PREVIEW_OK run=12 pages=2"
                    }.get(fault, "DORBIT_PREVIEW_OK run=12 pages=2")

        for fault in ("receipt", "map", "duplicate", "missing", None):
            with self.subTest(fault=fault), tempfile.TemporaryDirectory() as work, \
                    patch.object(trial, "SAVED", Path(work)), patch.object(trial, "build"), \
                    patch.object(trial.time, "time_ns", return_value=12), patch.object(trial.time, "time", return_value=1), \
                    patch.object(trial, "editor_job", side_effect=launch) as editor, patch("builtins.print"):
                if fault:
                    with self.assertRaises(SystemExit):
                        trial.check_preview("engine", ["Extras", "Lasers"])
                else:
                    trial.check_preview("engine", ["Extras", "Lasers"])
                editor.assert_called_once()

    def test_limits_are_opt_in_and_follow_memory(self):
        with patch.dict(os.environ, {}, clear=True), patch.object(os, "cpu_count", return_value=12), \
                patch.object(quick_checks, "available_mib", return_value=11000) as free, patch.object(trial, "run") as run:
            self.assertEqual(quick_checks.shader_options(), [])
            trial.build(Path("engine"))
            self.assertNotIn("MaxParallelActions", str(run.call_args))
            os.environ["DORBIT_WORKERS"] = "6"
            trial.build(Path("engine"))
            self.assertIn("-MaxParallelActions=3", run.call_args.args)
            self.assertIn("NumUnusedShaderCompilingThreads=9", quick_checks.shader_options()[0])
            free.return_value = 24000
            self.assertEqual(quick_checks.worker_limit(), 6)
            with patch.object(trial, "require_assets"), patch.object(trial, "require_package"), patch("builtins.print"):
                trial.package(Path("engine"))
            self.assertIn("-ubtargs=-MaxParallelActions=6", run.call_args.args)
            self.assertIn("NumUnusedShaderCompilingThreads=6", run.call_args.args[-1])


class StageTests(unittest.TestCase):
    def setUp(self):
        self.events = []
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.saved = Path(work.name)
        (self.saved / ".ready").touch()
        (self.saved / "TrialImport.json").touch()

        def run(*args, **options):
            log = next((arg[8:] for arg in map(str, args) if arg.startswith("-abslog=")), None)
            self.events.append("editor" if log else Path(args[0]).name if "Build.bat" in str(args[0]) else Path(args[1]).name)
            if log:
                Path(log).write_text("DORBIT_TRIAL_IMPORT_OK")

        for change in (patch.object(trial, "SAVED", self.saved), patch.object(trial, "TRIAL", self.saved),
                       patch.object(trial, "READY", self.saved / ".ready"), patch.object(trial, "run", run),
                       patch.object(quick_checks, "stage", self.events.append), patch.object(trial, "validate_assets"),
                       patch.object(trial, "require_assets"), patch.object(trial.radio_bank, "prepare"),
                       patch.object(trial.import_cache, "inputs", return_value={}),
                       patch.object(trial.import_cache, "outputs", return_value={}), patch("builtins.print")):
            change.start()
            self.addCleanup(change.stop)

    def test_import_takes_the_renderer_only_when_needed(self):
        prepared = ["export_scene.py", "build", "Build.bat"]
        with patch.object(trial.import_cache, "changes", return_value=[]) as changes:
            trial.prepare(Path("engine"))
            self.assertEqual(self.events, prepared)
            changes.return_value = None
            self.events.clear()
            trial.prepare(Path("engine"))
            self.assertEqual(self.events, prepared + ["render", "render", "editor"])
            changes.return_value = []
            self.events.clear()
            trial.prepare(Path("engine"), full=True)
            self.assertEqual(self.events[-1], "editor")

    def test_cancelled_wait_keeps_the_last_import(self):
        def stage(name):
            if name == "render":
                sys.exit("cancelled")

        with patch.object(trial.import_cache, "changes", return_value=None), patch.object(quick_checks, "stage", stage), \
                self.assertRaisesRegex(SystemExit, "cancelled"):
            trial.prepare(Path("engine"))
        self.assertTrue((self.saved / ".ready").exists() and (self.saved / "TrialImport.json").exists())
        self.assertNotIn("editor", self.events)

    def test_every_build_and_editor_asks_for_its_stage(self):
        for task in (trial.check_headless, trial.check_catalog, trial.check_motion, trial.check_menu, trial.check_editor_journey,
                     lambda engine: trial.check_preview(engine, ["Cargo"])):
            self.events.clear()
            with self.assertRaises((SystemExit, OSError)):  # The stand-in editor writes no report.
                task(Path("engine"))
            self.assertEqual(self.events, ["build", "Build.bat", "headless" if task is trial.check_headless else "render", "editor"])
        with patch.object(trial, "check_headless"), patch.object(trial, "check_flight"):
            self.events.clear()
            trial.check(Path("engine"))
            self.assertEqual(self.events, ["render", "editor"])

    def test_direct_runs_never_contact_a_launcher(self):
        patch.stopall()
        with patch.dict(os.environ, {"DORBIT_WORKERS": "3"}), patch.object(quick_checks, "Client") as client:
            os.environ.pop("DORBIT_STAGES", None)
            quick_checks.stage("render")
            client.assert_not_called()
            self.assertEqual(os.environ["DORBIT_WORKERS"], "3")
            os.environ["DORBIT_STAGES"] = "pipe"
            receive = client.return_value.__enter__.return_value.recv_bytes
            for reply, workers in ((b'{"workers": "5"}', "5"), (b'{"workers": null}', None)):
                receive.return_value = reply
                quick_checks.stage("render")
                self.assertEqual(os.environ.get("DORBIT_WORKERS"), workers)
            receive.return_value = b'{"error": "too late"}'
            with self.assertRaisesRegex(SystemExit, "too late"):
                quick_checks.stage("render")


class WaveTests(unittest.TestCase):
    def test_insufficient_capacity_explains_the_first_job_without_launching(self):
        with tempfile.TemporaryDirectory() as work, patch.object(wave, "capacity", return_value=(4, 1024)), \
                patch.object(wave.time, "sleep") as pause, patch.object(wave, "launch") as launch, \
                patch("sys.stderr", io.StringIO()) as errors:
            path = Path(work) / "plan.json"
            original = json.dumps({"jobs": [[str(wave.ROOT), "check", "--headless"]]})
            path.write_text(original)
            self.assertEqual(wave.wave(path), 75)
            self.assertEqual(pause.call_count, 2)
            launch.assert_not_called()
            self.assertEqual(path.read_text(), original)
            self.assertIn("headless", errors.getvalue())
            self.assertIn("5120 MiB", errors.getvalue())
            self.assertIn("1024 MiB", errors.getvalue())

    def test_capacity_retries_preserve_progress_and_print_a_resumable_plan(self):
        jobs = [[str(wave.ROOT), "build"], [str(wave.ROOT), "check", "--preview"]]
        plan = {"jobs": jobs, "pool": [str(wave.ROOT)]}
        with tempfile.TemporaryDirectory() as work, patch.object(wave.time, "sleep"), \
                patch.object(wave, "capacity", side_effect=[(0, 0), (8, 20000)] + [(1, 2000)] * 3), \
                patch.object(wave, "launch", return_value=0) as launch, patch("sys.stderr", io.StringIO()) as errors:
            path = Path(work) / "remaining.json"
            path.write_text(json.dumps(plan))
            self.assertEqual(wave.wave(path), 0)
            self.assertEqual(wave.wave(path), 75)
            self.assertEqual(launch.call_count, 1)
            self.assertEqual(launch.call_args.args[0], jobs[0])
            remaining = json.loads(errors.getvalue().split("\n", 2)[2])
            self.assertEqual(remaining, dict(plan, jobs=jobs[1:]))
            self.assertEqual(wave.resolve(remaining), jobs[1:])

    def test_missing_suite_rejected_before_dry_run_or_queue_submission(self):
        with tempfile.TemporaryDirectory() as work, patch.object(wave.subprocess, "run") as run:
            root = Path(work)
            (root / "Unreal").mkdir()
            (root / "Unreal/trial.py").touch()
            (root / "Unreal/quick_checks.py").touch()
            path = root / "plan.json"
            path.write_text(json.dumps({"jobs": [[str(wave.ROOT), "build"], [work, "python", "test_import_cache"]]}))
            for options in (["--dry-run"], ["--lane", str(path)]):
                with patch("sys.stderr", io.StringIO()) as errors, self.assertRaises(SystemExit) as failure:
                    wave.main([str(path), *options])
                self.assertEqual(failure.exception.code, 2)
                self.assertIn("test_import_cache.py", errors.getvalue())
            run.assert_not_called()

    def test_schedule_reserves_and_exclusivity(self):
        jobs = [["a", "check", "--preview"], ["b", "check", "--menu-pages", "Lasers"],
                ["b", "check", "--logic"], ["c", "check", "--headless"], ["d", "build"],
                ["e", "python", "test_import_cache"], ["f", "package"], ["g", "build"]]
        self.assertEqual(wave.select(jobs, 10, 20000)[0], [0, 4, 5])  # One editor at a time.
        self.assertEqual(wave.select(jobs[2:], 10, 20000)[0], [0, 1, 2, 3])
        self.assertEqual(wave.select(jobs, 3, 10000)[0], [0])
        self.assertEqual(wave.select(jobs, 10, 5000)[0], [])
        self.assertEqual(wave.select(jobs[6:], 10, 20000)[0], [0])
        self.assertEqual(wave.select(jobs[5:], 10, 20000)[0], [0])
        self.assertEqual(wave.classify(["check", "--hea"]), "exclusive")
        for args in (["play"], ["check", "--then", "build"], ["python", "unknown"]):
            with self.assertRaises(ValueError):
                wave.classify(args)

    def test_concurrent_launch_failure_and_no_mutation(self):
        barrier = threading.Barrier(2)
        def run(job, workers):
            barrier.wait(timeout=5)
            return 7 if job[0] == "a" else 75
        jobs = [["a", "check", "--preview"], ["b", "build"], ["c", "package"]]
        with tempfile.TemporaryDirectory() as work, patch.object(wave, "resolve", return_value=jobs), \
                patch.object(wave, "capacity", return_value=(8, 17000)), patch.object(wave, "launch", side_effect=run):
            state = Path(work) / "state"
            state.write_text(json.dumps({"jobs": jobs}))
            with patch("sys.stdout", io.StringIO()) as output:
                self.assertEqual(wave.wave(state), 7)
            self.assertIn("[a] ['check', '--preview'] exit=7", output.getvalue())
            self.assertIn("[b] ['build'] exit=75", output.getvalue())
            self.assertEqual(json.loads(state.read_text())["jobs"], jobs)

    def test_worker_runs_real_children_in_distinct_directories_then_yields(self):
        with tempfile.TemporaryDirectory() as work, patch.object(wave, "capacity", return_value=(8, 17000)):
            roots = [Path(work) / name for name in ("left", "right")]
            for root in roots:
                (root / "Unreal").mkdir(parents=True)
                (root / "Unreal/quick_checks.py").touch()
                (root / "Unreal/trial.py").write_text(
                    "from pathlib import Path\nimport os, sys, time\n"
                    "Path('start').write_text(os.environ['DORBIT_WORKERS'])\n"
                    "for _ in range(100):\n"
                    "    if len(list(Path('..').glob('*/start'))) == 2: break\n"
                    "    time.sleep(.05)\n"
                    "else: sys.exit(1)\n"
                    "Path('end').write_text(sys.argv[-1])\n")
            state = Path(work) / "state"
            jobs = [[str(roots[0]), "check", "--preview"], [str(roots[1]), "build"],
                    [str(roots[0]), "package"]]
            state.write_text(json.dumps({"jobs": jobs}))
            self.assertEqual(wave.wave(state), 0)
            self.assertEqual([p.joinpath("end").read_text() for p in roots], ["--preview", "build"])
            self.assertEqual(json.loads(state.read_text())["jobs"], jobs[2:])

    def test_pool_checks_import_before_reuse(self):
        with tempfile.TemporaryDirectory() as work, patch.object(wave, "git", side_effect=["current", ""] * 3), \
                patch.object(wave.radio_bank, "ready", side_effect=[False, True, True]) as bank, \
                patch.object(trial, "engine_dir"), patch.object(wave.import_cache, "inputs"), \
                patch.object(wave.import_cache, "changes", side_effect=[["orbit"], []]):
            root = Path(work)
            (root / "Unreal/Saved").mkdir(parents=True)
            (root / "Unreal/Saved/TrialImport.json").touch()
            self.assertFalse(wave.prepared(root, "current"))
            bank.assert_called_once_with(root / "Unreal/Content/Trial/Data/Radio")
            wave.import_cache.inputs.assert_not_called()
            self.assertFalse(wave.prepared(root, "current"))
            self.assertTrue(wave.prepared(root, "current"))

    def test_releases_fifo_between_waves_and_preserves_input(self):
        with tempfile.TemporaryDirectory() as work, patch("builtins.print"):
            root = Path(work)
            lane = root / "fake queue.py"
            lane.write_text("import json,sys,pathlib\n"
                            "state = pathlib.Path(sys.argv[-1])\n"
                            "p = json.loads(state.read_text())\n"
                            "p['jobs'].pop(0)\n"
                            "state.write_text(json.dumps(p))\n"
                            "with pathlib.Path(__file__).with_suffix('.log').open('a') as f: print('ticket', file=f)\n")
            plan = root / "plan.json"
            original = json.dumps({"jobs": [[str(wave.ROOT), "build"], [str(wave.ROOT), "check", "--preview"]]})
            plan.write_text(original)
            args = [str(plan), "--lane", str(lane)]
            with patch.object(wave, "capacity", return_value=(8, 20000)):
                self.assertEqual(wave.main(args + ["--dry-run"]), 0)
            self.assertFalse(lane.with_suffix(".log").exists())
            self.assertEqual(wave.main(args), 0)
            self.assertEqual(lane.with_suffix(".log").read_text().splitlines(), ["ticket", "ticket"])
            self.assertEqual(plan.read_text(), original)

    def test_pool_rejects_dirty_or_different_revision_and_never_resets(self):
        for state in (["other"], ["current", " M source.cpp"]):
            with patch.object(wave, "git", side_effect=state), patch.object(wave.import_cache, "inputs") as inputs:
                self.assertFalse(wave.prepared(wave.ROOT, "current"))
                inputs.assert_not_called()
        plan = {"pool": [str(wave.ROOT)], "jobs": [["@pool", "check", "--headless"]]}
        with patch.object(wave, "git", return_value="current"), patch.object(wave, "prepared", return_value=True):
            self.assertEqual(wave.resolve(plan)[0][0], str(wave.ROOT))
            plan["jobs"] *= 2
            self.assertEqual(wave.select(wave.resolve(plan), 10, 20000)[0], [0])
        with patch.object(wave, "git", return_value="current"), patch.object(wave, "prepared", return_value=False):
            with self.assertRaises(ValueError):
                wave.resolve(plan)
