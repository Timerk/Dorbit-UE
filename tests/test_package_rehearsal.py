import contextlib
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from Unreal.Tools import rehearse_package as package


class PackageRehearsal(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.work = Path(temp.name).resolve()
        self.source = self.work / "checkout/build/Windows"
        for name in package.REQUIRED:
            path = self.source / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"baseline")
        self.start = self.source / "Dorbit.exe"
        override = patch.multiple(package, ROOT=self.work / "checkout", BUILD=self.source)
        override.start()
        self.addCleanup(override.stop)

    def stage(self, previous=None):
        with contextlib.redirect_stdout(io.StringIO()):
            return package.rehearse(self.work, previous)

    def test_update_rollback_and_reinstall(self):
        extra = self.source / "removed.dll"
        extra.write_bytes(b"old")
        previous = self.stage()
        before = package.inventory(previous / "Windows")
        extra.unlink()
        self.start.write_bytes(b"revision")
        (self.source / "added.dll").write_bytes(b"new")
        run = self.stage(previous)
        self.assertNotEqual(run, previous)
        self.assertEqual(package.inventory(previous / "Windows"), before)
        self.assertEqual(package.inventory(run / "Previous"), before)
        self.assertEqual(package.inventory(run / "Windows"), package.inventory(self.source))

    def test_missing_and_modified_files_fail(self):
        previous = self.stage()
        with self.assertRaisesRegex(ValueError, "differ"):
            self.stage(previous)
        self.start.write_bytes(b"revision")
        (previous / "Windows/Dorbit.exe").write_bytes(b"mismatch")
        with self.assertRaisesRegex(ValueError, "bytes changed"):
            self.stage(previous)
        self.start.unlink()
        with self.assertRaisesRegex(ValueError, "Incomplete"):
            self.stage()

    def test_transient_directory_lock_and_failed_update(self):
        previous = self.stage()
        self.start.write_bytes(b"revision")
        original = Path.rename
        attempts = []

        def lock(path, destination):
            attempts.append(path.name)
            if len(attempts) == 1 or path.name == "Update":
                raise PermissionError("locked")
            return original(path, destination)

        with patch.object(Path, "rename", lock), patch.object(package.time, "sleep"):
            with self.assertRaises(PermissionError):
                self.stage(previous)
        self.assertEqual(attempts, ["Windows"] * 2 + ["Update"] * 21 + ["Previous"])
        run, = set(self.work.glob("DorbitRelease-*")) - {previous}
        self.assertEqual(package.inventory(run / "Windows"), package.inventory(previous / "Windows"))

    def test_reject_checkout_and_player_files(self):
        with self.assertRaisesRegex(ValueError, "checkout"):
            package.rehearse(self.source)
        (self.source / "Dorbit/sAvEd").mkdir()
        with self.assertRaisesRegex(ValueError, "Saved"):
            self.stage()
