"""Exercise the multi-worktree helpers without a live queue or game process."""
import json
from pathlib import Path
import stat
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from tools import export_scene, scene_cache, trial_queue
from Unreal import import_cache


class SceneCacheTest(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = Path(work.name)
        self.local = self.root / "first/scene"
        self.other = self.root / "second/scene"
        self.shared = self.root / "cache" / scene_cache.EXPORT_KEY
        self.mesh = Path("sector/site.mesh")
        (self.local / self.mesh).parent.mkdir(parents=True)
        (self.local / self.mesh).write_bytes(b"mesh")
        digest = import_cache.files_key(self.local, self.local.rglob("*"))
        self.marker = self.local / ".exported"
        self.marker.write_text(json.dumps({"key": scene_cache.EXPORT_KEY, "files": {"sector/site.mesh": 4}}))
        for change in (patch.object(scene_cache, "SCENE_HASH", digest),
                       patch.object(scene_cache, "cache_root", return_value=self.shared.parent),
                       patch.object(export_scene, "SCENE", self.local),
                       patch.object(export_scene, "cache_key", return_value=scene_cache.EXPORT_KEY),
                       patch("builtins.print")):
            change.start()
            self.addCleanup(change.stop)

    def test_isolated_copies_and_normal_exporter_reuse(self):
        self.assertTrue(scene_cache.transfer(seed=True))
        (self.local / self.mesh).write_bytes(b"edit")
        self.assertFalse(scene_cache.transfer(seed=True))
        export_scene.SCENE = self.other
        self.assertTrue(scene_cache.transfer())
        self.assertEqual((self.other / self.mesh).read_bytes(), b"mesh")
        with patch("sys.argv", ["export_scene.py", "--reuse"]), patch("subprocess.check_output") as godot:
            export_scene.main()
            godot.assert_not_called()
        (self.other / self.mesh).write_bytes(b"work")
        self.assertFalse(scene_cache.transfer())
        self.assertEqual((self.other / self.mesh).read_bytes(), b"work")
        self.assertEqual((self.shared / self.mesh).read_bytes(), b"mesh")

    def test_never_publish_changed_or_incomplete_sources(self):
        (self.local / self.mesh).write_bytes(b"edit")
        with self.assertRaises(ValueError):
            scene_cache.transfer(seed=True)
        (self.local / self.mesh).write_bytes(b"mesh")
        self.marker.write_text("{}")
        with self.assertRaises(ValueError):
            scene_cache.transfer(seed=True)
        self.assertEqual(list(self.shared.parent.iterdir()), [])

    def test_bad_cache_does_not_expose_partial_scene(self):
        scene_cache.transfer(seed=True)
        export_scene.SCENE = self.other
        (self.shared / self.mesh).write_bytes(b"edit")
        with self.assertRaises(ValueError):
            scene_cache.transfer()
        self.assertEqual(list(self.other.parent.iterdir()), [])
        (self.shared / self.mesh).write_bytes(b"mesh")
        (self.shared / ".exported").write_text("bad")
        with self.assertRaises(ValueError):
            scene_cache.transfer()
        self.assertFalse(self.other.exists())

    def test_exporter_change_and_concurrent_publication(self):
        export_scene.cache_key.side_effect = [scene_cache.EXPORT_KEY, "changed"]
        with self.assertRaises(ValueError):
            scene_cache.transfer(seed=True)
        self.assertFalse(self.shared.exists())
        export_scene.cache_key.side_effect = None
        original = scene_cache.copy_verified

        def competing_writer(source, target):
            original(source, target)
            self.shared.mkdir()
            (self.shared / "winner").write_bytes(b"other")

        with patch.object(scene_cache, "copy_verified", competing_writer):
            self.assertFalse(scene_cache.transfer(seed=True))
        self.assertEqual([p.name for p in self.shared.iterdir()], ["winner"])

    def test_linked_inputs_are_not_followed(self):
        for mode, attributes in ((stat.S_IFLNK, 0), (stat.S_IFDIR, stat.FILE_ATTRIBUTE_REPARSE_POINT)):
            info = SimpleNamespace(st_mode=mode, st_file_attributes=attributes)
            with patch.object(Path, "lstat", return_value=info), self.assertRaisesRegex(ValueError, "linked scene"):
                scene_cache.is_folder(self.local)

    def test_copy_failure_leaves_no_partial_scene(self):
        with patch.object(scene_cache, "copy_verified", side_effect=OSError("disk full")):
            with self.assertRaises(OSError):
                scene_cache.transfer(seed=True)
        self.assertEqual(list(self.shared.parent.iterdir()), [])

    def test_missing_cache_falls_back_to_bounded_prepare_and_preserves_exit_code(self):
        with patch("sys.argv", ["scene_cache.py", "prepare", "--full"]), patch("subprocess.run") as run:
            export_scene.SCENE = self.other
            run.return_value.returncode = 7
            with self.assertRaises(SystemExit) as result:
                scene_cache.main()
            self.assertEqual(result.exception.code, 7)
            self.assertEqual(run.call_args.args[0][1:], [export_scene.ROOT / "Unreal/trial.py", "prepare", "--full"])
            self.assertFalse(self.other.exists())


class TrialQueueTest(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.lane = Path(work.name) / "fake queue.py"
        self.record = self.lane.with_suffix(".jsonl")
        self.lane.write_text(
            "from pathlib import Path\nimport json, sys\n"
            "with Path(__file__).with_suffix('.jsonl').open('a') as log:\n"
            "    print(json.dumps(sys.argv[1:]), file=log)\n"
            "sys.exit(9 if '--menu' in sys.argv else 0)\n")
        self.options = ["--lane", str(self.lane), "world"]

    def test_new_ticket_per_stage_and_stop_on_failure(self):
        result = trial_queue.main(self.options + ["prepare", "--then", "check", "--menu", "--then", "package"])
        self.assertEqual(result, 9)
        first, second = [json.loads(line) for line in self.record.read_text().splitlines()]
        self.assertEqual(first[:2], ["world-1-prepare", "--"])
        self.assertEqual(first[3:], [str(trial_queue.ROOT / "tools/scene_cache.py"), "prepare"])
        self.assertEqual(second[:2], ["world-2-check", "--"])
        self.assertEqual(second[3:], [str(trial_queue.ROOT / "Unreal/trial.py"), "check", "--menu"])

    def test_no_submission_for_dry_run_or_invalid_batches(self):
        with patch("builtins.print") as show:
            self.assertEqual(trial_queue.main(["--dry-run", *self.options, "prepare", "--then", "check"]), 0)
            self.assertEqual(show.call_count, 2)
        for group in ([], ["prepare", "--then"], ["check", "--then", "play"], ["prepare", "--menu"],
                      ["--then", "check"], ["check", "--then", "--then", "build"]):
            with patch("sys.stderr"), self.assertRaises(SystemExit):
                trial_queue.main(self.options + group)
        self.assertFalse(self.record.exists())

    def test_missing_launcher_never_runs_unqueued(self):
        with patch.dict("os.environ", {}, clear=True), patch("sys.stderr"), patch("subprocess.run") as run:
            with self.assertRaises(SystemExit):
                trial_queue.main(["world", "check"])
            run.assert_not_called()
