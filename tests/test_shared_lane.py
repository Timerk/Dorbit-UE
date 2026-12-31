"""Exercise the shared launcher with temporary queues and synthetic jobs. Never starts Unreal."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

from tools import lane

ROOT = Path(__file__).resolve().parents[1]
REVIEWED = lane.REVIEWED
MODES = {function for _, functions in lane.CHECKS.values() for function in functions}
# Stands in for trial.py and for custom wrappers. It runs until the test creates LABEL.go.
JOB = "import os, pathlib, subprocess, sys, time\n" + "".join(
    f"def {name}(): pass\n" for name in (*lane.LAUNCHERS, *sorted(MODES))) + """
if __name__ == "__main__":
    out, name = pathlib.Path(os.environ["JOB_OUT"]), os.environ["JOB_NAME"]
    child = os.environ.get("JOB_CHILD")
    if child:
        flags = subprocess.DETACHED_PROCESS
        (out / (name + ".child")).write_text(str(subprocess.Popen([child, "-n", "60", "127.0.0.1"],
            creationflags=flags, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).pid))
    (out / (name + ".start")).write_text(f"{time.time()} {os.environ.get('DORBIT_WORKERS')}")
    limit = time.time() + float(os.environ.get("JOB_SECONDS", "30"))
    while time.time() < limit and not (out / (name + ".go")).exists():
        time.sleep(.02)
    (out / (name + ".end")).write_text(str(time.time()))
    sys.exit(int(os.environ.get("JOB_CODE", "0")))
"""
# The ticket protocol of the launcher that this one replaces. Clients started before an update keep using it.
LEGACY = '''
import ctypes, os, pathlib, subprocess, sys, time
QUEUE = pathlib.Path(__file__).with_name("lane-queue"); QUEUE.mkdir(exist_ok=True)
def alive(pid):
    k = ctypes.windll.kernel32; h = k.OpenProcess(0x1000, False, pid)
    if not h: return False
    code = ctypes.c_ulong(); k.GetExitCodeProcess(h, ctypes.byref(code)); k.CloseHandle(h)
    return code.value == 259
def head():
    for t in sorted(QUEUE.glob("*.ticket")):
        try: pid = int(t.stem.split("-")[1])
        except (IndexError, ValueError): continue
        if alive(pid): return t
        t.unlink(missing_ok=True)
def main():
    ticket = QUEUE / f"{time.time_ns()}-{os.getpid()}.ticket"
    ticket.write_text(sys.argv[1])
    try:
        while head() != ticket: time.sleep(.1)
        return subprocess.run(sys.argv[3:]).returncode
    finally: ticket.unlink(missing_ok=True)
'''
DRIVER = """
import json, pathlib, sys
work = pathlib.Path(__file__).parent
settings = json.loads((work / "settings.json").read_text())
sys.path.insert(0, str(work))
if sys.argv[1] == "legacy":
    import legacy as lane
    lane.BUSY = (settings["probe"],)
else:
    import lane
    lane.REVIEWED = frozenset(settings["reviewed"])
    lane.BUSY = (settings["probe"],)
    lane.POLL_SECONDS = .1
    lane.LIMIT_SECONDS = settings["limit"]
    lane.capacity = lambda: tuple(json.loads((work / "capacity.json").read_text()))
del sys.argv[1]
sys.exit(lane.main())
"""


def make_checkout(root):
    for name, text in (("Unreal/trial.py", JOB), ("Unreal/quick_checks.py", "checks"), ("tools/background.py", "desktop")):
        (root / name).parent.mkdir(parents=True, exist_ok=True)
        (root / name).write_text(text)
    return root


class ClassificationTests(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = make_checkout(Path(work.name).resolve() / "checkout")
        reviewed = frozenset(item.split(":")[-1] for item in lane.unreviewed(self.root, sorted(MODES)))
        environment = {k: v for k, v in os.environ.items() if k not in ("UE_59_ROOT", "DORBIT_WORKERS")}
        for change in (patch.object(lane, "REVIEWED", reviewed), patch.dict(os.environ, environment, clear=True)):
            change.start()
            self.addCleanup(change.stop)
        self.trial = str(self.root / "Unreal/trial.py")

    def role(self, *args, program=("py", "-3.12")):
        return lane.classify([*program, self.trial, *args])[0]

    def test_documented_tasks_from_any_directory(self):
        for args, role in ((["build"], "build"), (["check", "--logic"], "logic"), (["check", "--headless"], "headless"),
                           (["check", "--menu"], "render"), (["check", "--catalog"], "render"),
                           (["check", "--preview"], "render"), (["check", "--motion"], "render"),
                           (["check", "--route-motion"], "render"), (["check", "--menu-pages", "Cargo", "Lasers"], "render")):
            for program in (("py", "-3.12"), ("C:/Python/python.exe",)):
                self.assertEqual(lane.classify([*program, self.trial, *args]),
                                 (role, os.path.normcase(self.root), None))

    def test_everything_else_runs_alone(self):
        for args in ([], ["check"], ["prepare"], ["package"], ["check-package"], ["check-pair"], ["play"], ["play-pair"],
                     ["build", "--full"], ["check", "--hea"], ["check", "--logic", "--menu"], ["check", "--outpost"],
                     ["check", "--menu-pages"], ["check", "--menu-pages", "Cargo", "Cargo"],
                     ["check", "--menu-pages", "Cargo", "--motion"], ["check", "--session", "trade"]):
            self.assertEqual(self.role(*args), "exclusive", args)
        for command in (["py", "-3.12", "perf.py", "build"], ["py", "-X", "dev", self.trial, "build"],
                        ["py", "-2", self.trial, "build"], ["bash", "-c", f"{self.trial} build"], ["py"],
                        ["py", str(self.root / "missing/Unreal/trial.py"), "build"],
                        ["py", "tools/scene_cache.py", "prepare"], ["py", "tools/trial_wave.py", "--worker", "state"]):
            self.assertEqual(lane.classify(command)[0], "exclusive", command)

    def test_changed_old_or_unusual_checkouts_run_alone(self):
        for variable, value in (("UE_59_ROOT", "D:/UE"), ("DORBIT_WORKERS", "0"), ("DORBIT_WORKERS", "all")):
            with patch.dict(os.environ, {variable: value}):
                self.assertEqual(self.role("build"), "exclusive")
        trial = Path(self.trial)
        trial.write_text(JOB.replace("def check_menu(): pass", "def check_menu(): play()"))
        role, _, reason = lane.classify(["py", self.trial, "check", "--menu"])
        self.assertEqual(role, "exclusive")
        self.assertIn("check_menu:", reason)
        self.assertEqual(self.role("check", "--headless"), "headless")
        trial.write_text("raise SystemExit(1)\ndef main(:")
        self.assertEqual(self.role("build"), "exclusive")
        trial.write_text(JOB)
        (self.root / "Unreal/quick_checks.py").unlink()
        self.assertEqual(self.role("build"), "exclusive")

    @unittest.skipUnless(os.name == "nt", "Uses a directory junction")
    def test_shared_output_folder_runs_alone(self):
        shared = self.root.parent / "shared"
        shared.mkdir()
        subprocess.run(["cmd", "/c", "mklink", "/J", str(self.root / "Unreal/Saved"), str(shared)],
                       check=True, stdout=subprocess.DEVNULL)
        self.assertIn("linked Saved", lane.classify(["py", self.trial, "build"])[2])

    def test_this_checkout_is_reviewed(self):
        with patch.object(lane, "REVIEWED", REVIEWED):
            changed = lane.unreviewed(ROOT, sorted(MODES))
        if changed:
            self.skipTest("Affected tasks run alone until reviewed: " + " ".join(changed))


@unittest.skipUnless(os.name == "nt", "The shared launcher requires Windows")
class SharedLaneTests(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        self.addCleanup(work.cleanup)
        self.work = Path(work.name).resolve()
        shutil.copyfile(lane.__file__, self.work / "lane.py")
        (self.work / "legacy.py").write_text(os.environ.get("DORBIT_LEGACY_LANE") and
                                             Path(os.environ["DORBIT_LEGACY_LANE"]).read_text() or LEGACY)
        (self.work / "driver.py").write_text(DRIVER)
        (self.work / "wrapper.py").write_text(JOB)
        self.out = self.work / "out"
        self.out.mkdir()
        # A harmless stand-in for Unreal processes. The unique name keeps parallel test runs apart.
        self.probe = self.work / f"lane-probe-{os.getpid()}.exe"
        shutil.copyfile(Path(os.environ["SystemRoot"]) / "System32/PING.EXE", self.probe)
        sample = make_checkout(self.work / "a")
        self.reviewed = [item.split(":")[-1] for item in lane.unreviewed(sample, sorted(MODES))]
        self.settings()
        self.capacity(10, 20000)
        self.clients = {}
        self.addCleanup(self.stop)

    def settings(self, limit=60):
        (self.work / "settings.json").write_text(json.dumps(
            {"reviewed": self.reviewed, "probe": self.probe.name, "limit": limit}))

    def capacity(self, cores, memory):
        draft = self.work / "capacity.tmp"
        draft.write_text(json.dumps([cores, memory]))
        os.replace(draft, self.work / "capacity.json")

    def stop(self):
        for client in self.clients.values():
            if client.poll() is None:
                client.kill()
            client.wait()
            client.stdout.close()

    def submit(self, name, checkout=None, *args, client="new", queued=True, **variables):
        script = make_checkout(self.work / checkout) / "Unreal/trial.py" if checkout else self.work / "wrapper.py"
        env = dict(os.environ, JOB_OUT=str(self.out), JOB_NAME=name, PYTHONDONTWRITEBYTECODE="1", **variables)
        for variable in ("UE_59_ROOT", "DORBIT_WORKERS"):
            env.pop(variable, None)
        before = self.tickets()
        self.clients[name] = subprocess.Popen(
            [sys.executable, self.work / "driver.py", client, name, "--", sys.executable, script, *args],
            env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if queued:
            self.until(lambda: self.tickets() - before, f"{name} to join")

    def tickets(self):
        return {path.name for path in (self.work / "lane-queue").glob("*.ticket")}

    def until(self, check, what):
        deadline = time.monotonic() + 20
        while not check():
            self.assertLess(time.monotonic(), deadline, f"Timed out waiting for {what}")
            time.sleep(.02)

    def started(self, *names):
        for name in names:
            self.until(lambda: (self.out / f"{name}.start").exists(), f"{name} to start")

    def waiting(self, *names):
        time.sleep(.7)  # Several polls, including a process listing.
        for name in names:
            self.assertFalse((self.out / f"{name}.start").exists(), f"{name} should wait")

    def finish(self, name, code=0):
        (self.out / f"{name}.go").touch()
        output, _ = self.clients[name].communicate(timeout=20)
        self.assertEqual(self.clients[name].returncode, code, output)
        return output

    def running(self, pid):
        listing = subprocess.run(["tasklist", "/fi", f"PID eq {pid}", "/fo", "csv", "/nh"],
                                 capture_output=True, text=True, errors="replace")
        return self.probe.name in listing.stdout

    def child(self, name):
        path = self.out / f"{name}.child"
        self.until(lambda: path.exists() and path.read_text(), f"{name}'s child")
        pid = int(path.read_text())
        self.addCleanup(subprocess.run, ["taskkill", "/f", "/pid", str(pid)], capture_output=True)
        return pid

    def test_compatible_checkouts_overlap_within_limits(self):
        self.submit("build", "a", "build")
        self.submit("menu", "b", "check", "--menu")
        self.submit("headless", "c", "check", "--headless")
        self.submit("logic", "d", "check", "--logic")
        self.started("build", "menu", "headless", "logic")  # None has been released yet.
        workers = {name: int((self.out / f"{name}.start").read_text().split()[1]) for name in self.clients}
        self.assertEqual(workers, {"build": 8, "menu": 3, "headless": 2, "logic": 1})
        self.submit("second-build", "e", "build")
        self.waiting("second-build")
        self.finish("menu")
        self.waiting("second-build")  # Still behind the first explicit build.
        self.assertIn("beside build", self.finish("logic"))
        self.finish("build")
        self.started("second-build")
        for name in ("second-build", "headless"):
            self.finish(name)
        self.assertEqual(list((self.work / "lane-queue").iterdir()), [])

    def test_same_checkout_and_second_renderer_wait(self):
        self.submit("menu", "a", "check", "--menu")
        self.started("menu")
        self.submit("same", "a", "check", "--logic")
        self.waiting("same")
        self.finish("menu")
        self.started("same")
        self.finish("same")
        self.submit("first", "a", "check", "--catalog")
        self.submit("second", "b", "check", "--route-motion")
        self.started("first")
        self.waiting("second")
        self.finish("first")
        self.finish("second")

    def test_exclusive_job_keeps_its_place_and_runs_alone(self):
        self.submit("menu", "a", "check", "--menu")
        self.started("menu")
        self.submit("perf")
        self.submit("build", "b", "build")
        self.waiting("perf", "build")  # The compatible build must not pass the benchmark.
        self.finish("menu")
        self.started("perf")
        self.assertEqual((self.out / "perf.start").read_text().split()[1], "None")  # No worker limit imposed.
        self.waiting("build")
        self.finish("perf", 0)
        self.started("build")
        self.finish("build")

    def test_simultaneous_arrivals_respect_order_and_limits(self):
        jobs = [("build", "build"), ("render", "check", "--menu"), (None,), ("headless", "check", "--headless"),
                ("logic", "check", "--logic"), ("build", "build"), ("render", "check", "--motion"), (None,)]
        for number, (role, *args) in enumerate(jobs):
            self.submit(f"job{number}", f"tree{number}" if role else None, *args, queued=False, JOB_SECONDS="0.5")
        for client in self.clients.values():
            output, _ = client.communicate(timeout=40)
            self.assertEqual(client.returncode, 0, output)
        times = {number: [float((self.out / f"job{number}.{edge}").read_text().split()[0]) for edge in ("start", "end")]
                 for number in range(len(jobs))}
        for left in times:
            for right in times:
                if left < right and times[left][0] < times[right][1] and times[right][0] < times[left][1]:
                    roles = jobs[left][0], jobs[right][0]
                    self.assertNotIn(None, roles)
                    self.assertNotEqual(*roles)

    def test_old_clients_are_barriers_in_both_directions(self):
        self.submit("old", client="legacy")
        self.started("old")
        self.submit("build", "a", "build")
        self.waiting("build")
        self.finish("old")
        self.submit("menu", "b", "check", "--menu")
        self.started("build", "menu")
        self.submit("old-next", client="legacy")
        self.submit("logic", "c", "check", "--logic")
        self.waiting("old-next", "logic")
        self.finish("build")
        self.waiting("old-next", "logic")  # The menu still holds an earlier ticket.
        self.finish("menu")
        self.started("old-next")
        self.waiting("logic")
        self.finish("old-next")
        self.finish("logic")

    def test_resource_pressure(self):
        self.capacity(10, -1)
        self.submit("build", "a", "build")
        self.waiting("build")
        self.capacity(10, 9000)
        self.started("build")
        self.submit("headless", "b", "check", "--headless")
        self.capacity(10, 20000)
        self.waiting("headless")  # Memory promised to the build stays reserved, whatever the current sample.
        self.finish("build")
        self.started("headless")
        self.capacity(1, 20000)
        self.submit("menu", "c", "check", "--menu")
        self.waiting("menu")
        self.capacity(9, 20000)
        self.started("menu")
        self.finish("menu")
        self.finish("headless")
        # Too tight to share. The first in line still runs, alone and without imposed limits.
        self.capacity(0, 100)
        self.submit("tight", "a", "build")
        self.started("tight")
        self.submit("logic", "b", "check", "--logic")
        self.waiting("logic")
        self.assertIn("too little spare capacity", self.finish("tight"))
        self.finish("logic")

    def test_user_editor_blocks_but_a_peer_job_does_not(self):
        self.submit("menu", "a", "check", "--menu", JOB_CHILD=str(self.probe))
        self.started("menu")
        self.submit("build", "b", "build")
        self.started("build")  # The probe belongs to the admitted menu job.
        editor = subprocess.Popen([self.probe, "-n", "60", "127.0.0.1"], stdout=subprocess.DEVNULL)
        try:
            self.submit("logic", "c", "check", "--logic")
            self.waiting("logic")
        finally:
            editor.kill()
            editor.wait()
        self.started("logic")
        self.child("menu")
        for name in ("menu", "build", "logic"):
            self.finish(name)

    def test_failed_job_reports_its_code_and_stops_leftovers(self):
        self.submit("build", "a", "build", JOB_CHILD=str(self.probe), JOB_CODE="7")
        pid = self.child("build")
        self.assertTrue(self.running(pid))
        self.assertIn("exit 7", self.finish("build", 7))
        self.assertFalse(self.running(pid))
        # Custom commands keep their previous behavior. Their leftovers still block the queue.
        self.submit("custom", JOB_CHILD=str(self.probe), JOB_CODE="9")
        pid = self.child("custom")
        self.finish("custom", 9)
        self.assertTrue(self.running(pid))
        self.submit("next", "a", "build")
        self.waiting("next")
        subprocess.run(["taskkill", "/f", "/pid", str(pid)], check=True, capture_output=True)
        self.started("next")
        self.finish("next")

    def test_killed_owner_releases_the_queue_with_its_process_tree(self):
        self.submit("perf", JOB_CHILD=str(self.probe))
        pid = self.child("perf")
        self.submit("build", "a", "build")
        self.waiting("build")
        self.clients["perf"].kill()
        self.started("build")
        self.assertFalse(self.running(pid))
        self.finish("build")
        self.assertFalse((self.out / "perf.end").exists())
        self.assertEqual(list((self.work / "lane-queue").iterdir()), [])

    def test_timeout_and_missing_command_leave_no_ticket(self):
        self.submit("perf")
        self.started("perf")
        self.settings(limit=.5)
        self.submit("late", "a", "build", queued=False)
        output, _ = self.clients["late"].communicate(timeout=20)
        self.assertEqual(self.clients["late"].returncode, 75, output)
        self.assertIn("gave up", output)
        self.assertFalse((self.out / "late.start").exists())
        self.finish("perf")
        missing = subprocess.run([sys.executable, self.work / "driver.py", "new", "missing", "--", "no-such-command"],
                                 capture_output=True)
        self.assertEqual(missing.returncode, 1)
        self.assertEqual(list((self.work / "lane-queue").iterdir()), [])

    def test_reused_process_id_does_not_hold_the_queue(self):
        other = subprocess.Popen([self.probe, "-n", "60", "127.0.0.1"], stdout=subprocess.DEVNULL)
        self.addCleanup(other.wait)
        self.addCleanup(other.kill)
        queue = self.work / "lane-queue"
        queue.mkdir()
        for pid, live in ((other.pid, False), (os.getpid(), True)):
            (queue / f"1-{pid}.ticket").write_text("old")
            (queue / f"1-{pid}.run").write_text("{}")
            with patch.object(lane, "QUEUE", queue):
                self.assertEqual([path.name for path in lane.tickets()], [f"1-{pid}.ticket"] if live else [])
            self.assertEqual(len(list(queue.iterdir())), 2 * live)

    def test_later_ticket_backs_off_when_an_earlier_one_appears(self):
        queue = self.work / "lane-queue"
        queue.mkdir()
        ticket = queue / f"5-{os.getpid()}.ticket"
        ticket.write_text("later")

        def capacity():
            (queue / f"4-{os.getpid()}.ticket").write_text("earlier")
            return 10, 20000

        with patch.object(lane, "QUEUE", queue), patch.object(lane, "capacity", capacity), \
                patch.object(lane, "foreign", return_value=[]):
            self.assertEqual(lane.admit(ticket, ["custom"]), (None, "behind earlier"))
        self.assertEqual(list(queue.glob("*.run")), [])

    def test_command_line_and_checkout_guard(self):
        for args in ([], ["label"], ["label", "command", "args"]):
            result = subprocess.run([sys.executable, self.work / "lane.py", *args], capture_output=True, text=True)
            self.assertEqual(result.returncode, 1)
            self.assertIn("lane.py LABEL -- COMMAND", result.stderr)
        result = subprocess.run([sys.executable, ROOT / "tools/lane.py", "x", "--", "no-such-command"],
                                capture_output=True, text=True)
        self.assertIn("outside the checkout", result.stderr)
        self.assertFalse((ROOT / "tools/lane-queue").exists())
        cores, memory = lane.capacity()
        self.assertLessEqual(cores, os.cpu_count())
        self.assertGreater(memory, -lane.RESERVE_MIB)


if __name__ == "__main__":
    unittest.main()
