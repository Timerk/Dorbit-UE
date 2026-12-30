"""Build the native marker fixture on Windows in a developer command prompt."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


@unittest.skipUnless(sys.platform == "win32" and shutil.which("cl"), "Requires Windows and MSVC")
class ReportFixture(unittest.TestCase):
    def test_interrupted_clean_concurrent_and_malformed_sessions(self):
        source = Path(__file__).resolve().with_name("session_reports.cpp")
        with tempfile.TemporaryDirectory() as work:
            subprocess.run(["cl", "/nologo", "/std:c++17", "/utf-8", "/EHsc", "/O2",
                            "/W4", "/WX", "/DNDEBUG", source], cwd=work, check=True, timeout=90)
            subprocess.run([Path(work) / "session_reports.exe"], cwd=work, check=True, timeout=30)
