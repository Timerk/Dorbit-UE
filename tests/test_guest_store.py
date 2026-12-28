"""Test guest ownership across process death with a synthetic local save."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile
import time
import unittest


PROBE = os.environ.get("DORBIT_TEST_GUEST_PROBE")


@unittest.skipUnless(sys.platform == "linux" or PROBE, "Linux C++17 or a built guest_store probe")
class GuestStoreTest(unittest.TestCase):
    def test_owner_exit_and_recovery(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            probe = Path(PROBE).resolve() if PROBE else root / "probe"
            if not PROBE:
                subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                                "-fno-exceptions", "-fno-rtti", Path(__file__).with_name("guest_store.cpp").resolve(),
                                "-o", probe], cwd=root, check=True, timeout=90)
            (root / "synthetic-only").write_bytes(b"guest test")
            with subprocess.Popen([probe, "hold"], cwd=root, stdin=subprocess.PIPE) as writer:
                try:
                    deadline = time.monotonic() + 8
                    while not (root / "ready").exists() and time.monotonic() < deadline:
                        self.assertIsNone(writer.poll())
                        time.sleep(.025)
                    self.assertTrue((root / "ready").exists())
                    subprocess.run([probe, "spectate"], cwd=root, check=True, timeout=10)
                finally:
                    writer.kill()
                    writer.wait(timeout=10)
            saved = root / "guest.profile"
            saved.chmod(0o400)
            try:
                subprocess.run([probe, "spectate"], cwd=root, check=True, timeout=10)
            finally:
                saved.chmod(0o600)
            subprocess.run([probe, "recover"], cwd=root, check=True, timeout=10)
