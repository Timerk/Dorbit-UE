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
REVIEWED, WHOLE = lane.REVIEWED, lane.WHOLE
CODE = sorted({name for _, _, names in lane.TASKS.values() for name in names})
# Stands in for trial.py and for custom wrappers. Each stage, or the whole job without stages, runs until
# the test creates its .go file or one for the job.
JOB = "import os, pathlib, subprocess, sys, time\n" + "".join(
    f"def {name}(): pass\n" for name in (*lane.LAUNCHERS, *CODE) if "/" not in name) + """
def act(out, job, stage=""):
    name, limit = job + stage, time.time() + float(os.environ.get("JOB_SECONDS", "30"))
    draft = out / (name + ".tmp")
    draft.write_text(f"{time.time()} {os.environ.get('DORBIT_WORKERS')} {os.getpid()}")
    draft.replace(out / (name + ".start"))
    while time.time() < limit and not any((out / (n + ".go")).exists() for n in (job, name)):
        time.sleep(.02)
    (out / (name + ".end")).write_text(str(time.time()))
    if os.environ.get("JOB_FAIL", stage) == stage:
        sys.exit(int(os.environ.get("JOB_CODE", "0")))
if __name__ == "__main__":
    out, name = pathlib.Path(os.environ["JOB_OUT"]), os.environ["JOB_NAME"]
    child = os.environ.get("JOB_CHILD")
    if child:
        flags = subprocess.DETACHED_PROCESS
        (out / (name + ".child")).write_text(str(subprocess.Popen([child, "-n", "60", "127.0.0.1"],
            creationflags=flags, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).pid))
    stages = os.environ.get("JOB_STAGES", "").split()
    if stages:
        import quick_checks
    os.environ.setdefault("JOB_FAIL", "." + stages[-1] if stages else "")
    for stage in stages:
        quick_checks.stage(stage)
        act(out, name, "." + stage)
    if not stages:
        act(out, name)
"""
# Real trial.py functions with a stand-in for every process they start.
FAKE_UNREAL = """
def fake_run(*args, **options):
    logs = [Path(str(arg)[8:]) for arg in args if str(arg).startswith("-abslog=")]
    program = Path(args[0])
    kind = logs[0].name.split("-")[0] if logs else program.stem if program.suffix == ".bat" else Path(args[1]).name
    begin, folder, job = time.time(), Path(os.environ["JOB_OUT"]), os.environ["JOB_NAME"]
    (folder / f"{job} {kind}").touch()
    # The menu check waits for the preparation that should run beside each of its stages.
    beside = {"menu Build": "prepare export_scene.py", "menu DorbitMenu": "prepare Build"}.get(f"{job} {kind}")
    while beside and not (folder / beside).exists() and time.time() < begin + 15:
        time.sleep(.02)
    time.sleep(.2)
    for path in logs:
        path.write_text("DORBIT_TRIAL_IMPORT_OK")
    with open(folder / "events", "a") as log:
        log.write(f"{job} {kind} {begin} {time.time()} {os.environ.get('DORBIT_WORKERS')}\\n")
run = fake_run
engine_dir = lambda: Path("engine")
require_assets = lambda: None
validate_assets = check_menu_result = lambda *args: None
radio_bank.prepare = lambda: None
import_cache.inputs = import_cache.outputs = lambda *args: {}
import_cache.changes = lambda *args: None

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
# The admission rules of the first overlapping launcher, reduced to unsplit builds and exclusive jobs.
PREVIOUS = '''
import json, os, pathlib, subprocess, sys, time
import legacy
QUEUE = pathlib.Path(__file__).with_name("lane-queue"); QUEUE.mkdir(exist_ok=True)
def claimed(ticket):
    try: return json.loads(ticket.with_suffix(".run").read_text())
    except (OSError, ValueError): return None
def ready(ticket, role, checkout):
    peers = []
    for t in sorted(QUEUE.glob("*.ticket")):
        if t != ticket and legacy.alive(int(t.stem.split("-")[1])):
            claim = claimed(t)
            if claim: peers.append(claim)
            elif t.name < ticket.name: return False
    if any(c["role"] == "exclusive" for c in peers): role = "exclusive"
    return not peers or role != "exclusive" and all(role != c["role"] and checkout != c["checkout"] for c in peers)
def main():
    role = "build" if sys.argv[-1] == "build" else "exclusive"
    checkout = os.path.normcase(pathlib.Path(sys.argv[4]).parents[1])
    ticket = QUEUE / f"{time.time_ns()}-{os.getpid()}.ticket"
    ticket.write_text(sys.argv[1]); claim = ticket.with_suffix(".run")
    try:
        while not ready(ticket, role, checkout): time.sleep(.1)
        claim.write_text(json.dumps({"role": role, "checkout": checkout, "reason": None, "beside": {},
                                     "cpu": 2, "mib": 4096, "budget": [10, 20000], "workers": 8}))
        return subprocess.run(sys.argv[3:]).returncode
    finally: claim.unlink(missing_ok=True); ticket.unlink(missing_ok=True)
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
    lane = __import__("previous" if sys.argv[1] == "previous" else "lane")
    lane.REVIEWED = lane.WHOLE = frozenset(settings["whole"])  # The previous launcher has only one set.
    if hasattr(lane, "deciding"):
        lane.REVIEWED = frozenset(settings["reviewed"])
    lane.BUSY = (settings["probe"],)
    lane.POLL_SECONDS = .1
    lane.LIMIT_SECONDS = settings["limit"]
    lane.capacity = lambda: tuple(json.loads((work / "capacity.json").read_text()))
del sys.argv[1]
sys.exit(lane.main())
"""


def make_checkout(root, split=True):
    """A synthetic checkout. Without stages it matches one from before they were added."""
    files = {name: name for name in (*lane.LAUNCHERS, *CODE) if "/" in name}
    files["Unreal/trial.py"] = JOB
    files["tools/scene_cache.py"] = ("import pathlib, subprocess, sys\n"
                                     "trial = pathlib.Path(__file__).parents[1] / 'Unreal/trial.py'\n"
                                     "sys.exit(subprocess.run([sys.executable, trial, *sys.argv[1:]]).returncode)\n")
    if split:
        files["Unreal/trial.py"] = JOB.replace("def build(): pass", "def build(): 'Asks for its stage'")
        files["Unreal/quick_checks.py"] = (ROOT / "Unreal/quick_checks.py").read_text(encoding="utf-8")
    for name, text in files.items():
        (root / name).parent.mkdir(parents=True, exist_ok=True)
        (root / name).write_text(text, encoding="utf-8")
    return root


def digests(root):
    return [item.split(":")[-1] for item in lane.unreviewed(root, CODE, ())]


class ClassificationTests(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = make_checkout(Path(work.name).resolve() / "checkout")
        self.old = make_checkout(Path(work.name).resolve() / "old", split=False)
        environment = {k: v for k, v in os.environ.items() if k not in ("UE_59_ROOT", "DORBIT_WORKERS")}
        for change in (patch.object(lane, "REVIEWED", frozenset(digests(self.root))),
                       patch.object(lane, "WHOLE", frozenset(digests(self.old))), patch.dict(os.environ, environment, clear=True)):
            change.start()
            self.addCleanup(change.stop)
        self.trial = str(self.root / "Unreal/trial.py")

    def stages(self, *args, script=None, program=("py", "-3.12")):
        stages, checkout, _ = lane.classify([*program, script or self.trial, *args])
        self.assertEqual(checkout, None if stages == ["exclusive"] else os.path.normcase(self.root))
        return " ".join(stages)

    def test_documented_tasks_from_any_directory(self):
        for args, stages in (("build", "build"), ("check --logic", "logic"), ("check --headless", "build headless"),
                             ("check --menu", "build render"), ("check --catalog", "build render"),
                             ("check --preview", "build render"), ("check --motion", "build render"),
                             ("check --route-motion", "build render"), ("check --menu-pages Cargo Lasers", "build render"),
                             ("check", "build headless render"), ("prepare", "prepare build render"),
                             ("prepare --full", "prepare build render")):
            for program in (("py", "-3.12"), ("C:/Python/python.exe",)):
                self.assertEqual(self.stages(*args.split(), program=program), stages, args)
        cache = str(self.root / "tools/scene_cache.py")
        for args in (["prepare"], ["prepare", "--full"]):
            self.assertEqual(self.stages(*args, script=cache), "prepare build render")
        for args in (["seed"], ["restore"], ["build"], ["check", "--menu"], ["prepare", "--fu"], []):
            self.assertEqual(self.stages(*args, script=cache), "exclusive", args)

    def test_everything_else_runs_alone(self):
        for args in ([], ["package"], ["check-package"], ["check-pair"], ["play"], ["play-pair"], ["export"],
                     ["build", "--full"], ["check", "--hea"], ["check", "--logic", "--menu"], ["check", "--outpost"],
                     ["check", "--menu-pages"], ["check", "--menu-pages", "Cargo", "Cargo"], ["prepare", "--menu"],
                     ["check", "--menu-pages", "Cargo", "--motion"], ["check", "--session", "trade"], ["check --menu"]):
            self.assertEqual(self.stages(*args), "exclusive", args)
        for command in (["py", "-3.12", "perf.py", "build"], ["py", "-X", "dev", self.trial, "build"],
                        ["py", "-2", self.trial, "build"], ["bash", "-c", f"{self.trial} build"], ["py"],
                        ["py", str(self.root / "missing/Unreal/trial.py"), "build"],
                        ["py", "tools/trial_wave.py", "--worker", "state"]):
            self.assertEqual(lane.classify(command)[0], ["exclusive"], command)

    def test_old_checkouts_keep_one_role_throughout(self):
        for args, stages in (("build", "build"), ("check --logic", "logic"), ("check --menu", "render"),
                             ("check --headless", "headless"), ("check", "exclusive"), ("prepare", "exclusive")):
            self.assertEqual(lane.classify(["py", str(self.old / "Unreal/trial.py"), *args.split()])[0], [stages], args)
        # A partly updated checkout matches neither version.
        (self.old / "Unreal/quick_checks.py").write_text((self.root / "Unreal/quick_checks.py").read_text())
        self.assertEqual(lane.classify(["py", str(self.old / "Unreal/trial.py"), "check", "--menu"])[0], ["exclusive"])

    def test_changed_or_unusual_checkouts_run_alone(self):
        for variable, value in (("UE_59_ROOT", "D:/UE"), ("DORBIT_WORKERS", "0"), ("DORBIT_WORKERS", "all")):
            with patch.dict(os.environ, {variable: value}):
                self.assertEqual(self.stages("build"), "exclusive")
        trial = Path(self.trial)
        original = trial.read_text()
        trial.write_text(original.replace("def check_menu(): pass", "def check_menu(): play()"))
        stages, _, reason = lane.classify(["py", self.trial, "check", "--menu"])
        self.assertEqual(stages, ["exclusive"])
        self.assertIn("check_menu:", reason)
        self.assertEqual(self.stages("check", "--headless"), "build headless")
        trial.write_text("raise SystemExit(1)\ndef main(:")
        self.assertEqual(self.stages("build"), "exclusive")
        trial.write_text(original)
        (self.root / "tools/export_scene.py").write_text("changed")
        self.assertEqual(self.stages("prepare"), "exclusive")
        self.assertEqual(self.stages("build"), "build")
        (self.root / "Unreal/quick_checks.py").unlink()
        self.assertEqual(self.stages("build"), "exclusive")

    @unittest.skipUnless(os.name == "nt", "Uses a directory junction")
    def test_shared_output_folder_runs_alone(self):
        shared = self.root.parent / "shared"
        shared.mkdir()
        for link, args in (("build", ["prepare"]), ("Unreal/Saved", ["build"])):
            subprocess.run(["cmd", "/c", "mklink", "/J", str(self.root / link), str(shared)],
                           check=True, stdout=subprocess.DEVNULL)
            self.assertIn(f"linked {link}", lane.classify(["py", self.trial, *args])[2])

    def test_this_checkout_is_reviewed(self):
        changed = lane.unreviewed(ROOT, CODE, REVIEWED)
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
        (self.work / "previous.py").write_text(os.environ.get("DORBIT_PREVIOUS_LANE") and
                                               Path(os.environ["DORBIT_PREVIOUS_LANE"]).read_text() or PREVIOUS)
        (self.work / "driver.py").write_text(DRIVER)
        (self.work / "wrapper.py").write_text(JOB)
        self.out = self.work / "out"
        self.out.mkdir()
        # A harmless stand-in for Unreal processes. The unique name keeps parallel test runs apart.
        self.probe = self.work / f"lane-probe-{os.getpid()}.exe"
        shutil.copyfile(Path(os.environ["SystemRoot"]) / "System32/PING.EXE", self.probe)
        self.reviewed = [*digests(make_checkout(self.work / "sample")), *REVIEWED]
        self.whole = digests(make_checkout(self.work / "sample", split=False))
        self.settings()
        self.capacity(10, 20000)
        self.clients = {}
        self.addCleanup(self.stop)

    def settings(self, limit=60):
        (self.work / "settings.json").write_text(json.dumps(
            {"reviewed": self.reviewed, "whole": self.whole, "probe": self.probe.name, "limit": limit}))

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

    def submit(self, name, checkout=None, *args, client="new", queued=True, split=True, script="Unreal/trial.py",
               **variables):
        script = make_checkout(self.work / checkout, split) / script if checkout else self.work / "wrapper.py"
        env = dict(os.environ, JOB_OUT=str(self.out), JOB_NAME=name, PYTHONDONTWRITEBYTECODE="1", **variables)
        if checkout and split:
            env["JOB_STAGES"] = " ".join(lane.trial_task(list(args))[1])
        for variable in {"UE_59_ROOT", "DORBIT_WORKERS"} - set(variables):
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

    def end(self, *names):
        """Let a job complete, or one stage such as menu.build. Returns once that stage is over."""
        for name in names:
            (self.out / f"{name}.go").touch()
            if "." in name:
                self.until((self.out / f"{name}.end").exists, f"{name} to end")

    def finish(self, name, code=0):
        self.end(name)
        output, _ = self.clients[name].communicate(timeout=20)
        self.assertEqual(self.clients[name].returncode, code, output)
        return output

    def workers(self, name):
        return (self.out / f"{name}.start").read_text().split()[1]

    def assert_empty(self):
        self.assertEqual(list((self.work / "lane-queue").iterdir()), [])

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

    def test_prepare_works_beside_a_catalog_and_imports_after_it(self):
        self.submit("catalog", "a", "check", "--catalog")
        self.started("catalog.build")
        self.submit("prepare", "b", "prepare", "--full", script="tools/scene_cache.py")
        self.started("prepare.prepare")  # Beside the catalog's build.
        self.end("catalog.build")
        self.started("catalog.render")
        self.end("prepare.prepare")
        self.started("prepare.build")  # Beside the catalog's rendering.
        self.end("prepare.build")
        self.waiting("prepare.render")
        self.finish("catalog")
        self.started("prepare.render")
        self.assertIn("next stage", self.finish("prepare"))
        self.assert_empty()

    def test_rendering_checks_build_beside_each_other(self):
        self.submit("menu", "a", "check", "--menu")
        self.started("menu.build")
        self.submit("motion", "b", "check", "--route-motion", DORBIT_WORKERS="4")
        self.waiting("motion.build")
        self.end("menu.build")
        self.started("menu.render", "motion.build")
        self.assertEqual([self.workers(name) for name in ("menu.build", "menu.render", "motion.build")], ["8", "8", "2"])
        self.end("motion.build")
        self.waiting("motion.render")
        self.finish("menu")
        self.started("motion.render")
        self.assertEqual(self.workers("motion.render"), "4")  # A fresh share within the submitter's own limit.
        self.finish("motion")
        self.assert_empty()

    def test_full_check_keeps_its_checkout_between_stages(self):
        self.submit("catalog", "a", "check", "--catalog")
        self.end("catalog.build")
        self.started("catalog.render")
        self.submit("full", "b", "check")
        self.end("full.build")
        self.submit("same", "b", "check", "--logic")
        self.waiting("full.headless", "same.logic")  # The full check holds no stage now, only its checkout.
        self.finish("catalog")
        self.end("full.headless")
        self.started("full.render")
        self.waiting("same.logic")
        self.finish("full")
        self.started("same.logic")
        self.finish("same")

    def test_editors_never_overlap(self):
        """An editor can stop the Zen server that another one uses. Builds still run beside either kind."""
        self.submit("headless", "a", "check", "--headless")
        self.end("headless.build")
        self.started("headless.headless")
        self.submit("catalog", "b", "check", "--catalog")
        self.end("catalog.build")
        self.submit("old", "c", "check", "--headless", split=False)
        self.waiting("catalog.render", "old")
        self.finish("headless")
        self.started("catalog.render")
        self.waiting("old")
        self.finish("catalog")
        self.started("old")
        self.submit("full", "d", "check")
        self.end("full.build")
        self.waiting("full.headless")
        self.finish("old")
        self.started("full.headless")
        self.finish("full")
        self.assert_empty()

    def test_old_checkouts_overlap_as_whole_jobs(self):
        self.submit("build", "a", "build", split=False)
        self.submit("menu", "b", "check", "--menu", split=False)
        self.submit("logic", "d", "check", "--logic", split=False)
        self.started("build", "menu", "logic")  # None has been released yet.
        self.assertEqual([self.workers(name) for name in self.clients], ["8", "3", "1"])
        self.submit("headless", "c", "check", "--headless", split=False)
        self.submit("second-build", "e", "build")
        self.waiting("headless", "second-build.build")
        self.finish("menu")
        self.started("headless")
        self.waiting("second-build.build")  # Still behind the first explicit build.
        self.assertIn("beside build", self.finish("logic"))
        self.finish("build")
        self.started("second-build.build")
        self.submit("render", "f", "check", "--menu")
        self.submit("prepare", "g", "prepare", split=False)
        self.waiting("render.build", "prepare")
        for name in ("second-build", "headless", "render", "prepare"):
            self.finish(name)
        self.assert_empty()

    def test_exclusive_job_keeps_its_place_and_runs_alone(self):
        self.submit("menu", "a", "check", "--menu")
        self.started("menu.build")
        self.submit("perf")
        self.submit("build", "b", "build")
        self.waiting("perf", "build.build")  # The compatible build must not pass the benchmark.
        self.end("menu.build")
        self.started("menu.render")  # The benchmark does not hold back a job that started before it.
        self.waiting("perf", "build.build")
        self.finish("menu")
        self.started("perf")
        self.assertEqual(self.workers("perf"), "None")  # No worker limit imposed.
        self.waiting("build.build")
        self.finish("perf", 0)
        self.started("build.build")
        self.finish("build")

    def test_simultaneous_arrivals_respect_order_and_limits(self):
        jobs = [("build", True), ("check --menu", True), ("", True), ("check", True), ("prepare", True),
                ("check --logic", True), ("check --motion", True), ("check --headless", False), ("", True)]
        for number, (args, split) in enumerate(jobs):
            self.submit(f"job{number}", args and f"tree{number}", *args.split(), split=split, queued=False, JOB_SECONDS="1")
        for client in self.clients.values():
            output, _ = client.communicate(timeout=100)
            self.assertEqual(client.returncode, 0, output)
        spans = []
        for path in self.out.glob("*.start"):
            job, _, stage = path.stem.partition(".")
            args, split = jobs[int(job[3:])]
            stage = stage or (args and lane.trial_task(args.split())[0] or "exclusive")
            spans.append((float(path.read_text().split()[0]), float(path.with_suffix(".end").read_text()), stage, job))
        self.assertEqual(len(spans), 15)
        for left in spans:
            for right in spans:
                if left[3] < right[3] and left[0] < right[1] and right[0] < left[1]:
                    self.assertNotEqual(left[2], right[2])
                    self.assertFalse(left[2] in lane.EDITORS and right[2] in lane.EDITORS)
                    self.assertNotIn("exclusive", (left[2], right[2]))
        self.assert_empty()

    def test_old_clients_are_barriers_in_both_directions(self):
        for client in ("legacy", "previous"):
            with self.subTest(client):
                old, build, menu, after, logic = (f"{client}-{name}" for name in ("old", "build", "menu", "after", "logic"))
                self.submit(old, "z", "build", client=client, split=False)
                self.started(old)
                self.submit(build, "a", "build")
                self.waiting(build + ".build")
                self.finish(old)
                self.started(build + ".build")
                self.end(build)
                self.submit(menu, "b", "check", "--menu")
                self.started(menu + ".build")
                self.submit(after, "z", "build", client=client, split=False)
                self.submit(logic, "c", "check", "--logic")
                self.end(menu + ".build")
                self.started(menu + ".render")  # Stages continue in front of a waiting old client.
                self.waiting(after, logic + ".logic")
                self.finish(menu)
                self.started(after)
                self.waiting(logic + ".logic")
                self.finish(after)
                self.finish(logic)

    def test_waiting_stage_gets_free_resources_first(self):
        self.submit("catalog", "a", "check", "--catalog")
        self.end("catalog.build")
        self.started("catalog.render")
        self.submit("menu", "b", "check", "--menu")
        self.end("menu.build")
        self.waiting("menu.render")
        self.submit("build", "c", "build")
        self.started("build.build")  # It passes the menu only while the catalog holds the renderer.
        self.capacity(10, 5000)
        self.finish("catalog")
        self.submit("logic", "d", "check", "--logic")
        self.waiting("menu.render", "logic.logic")  # Small enough to start, but the menu is next.
        self.finish("build")
        self.started("menu.render")  # Alone, since it needs more than is free.
        self.assertEqual(self.workers("menu.render"), "None")
        self.capacity(10, 20000)
        self.waiting("logic.logic")
        self.finish("menu")
        self.finish("logic")

    def test_import_needs_more_memory_than_other_rendering(self):
        self.capacity(10, 11000)
        for name, args, tree in (("menu", "check --menu", "a"), ("prepare", "prepare", "c")):
            self.submit(name, tree, *args.split())
            if name == "prepare":
                self.end("prepare.prepare")
            self.started(name + ".build")
            self.submit(name + "-logic", tree + "-logic", "check", "--logic")
            self.started(name + "-logic.logic")
            self.end(name + ".build")
            if name == "menu":
                self.started("menu.render")
            else:
                self.waiting("prepare.render")
            self.finish(name + "-logic")
            self.finish(name)

    def test_resource_pressure(self):
        self.capacity(10, -1)
        self.submit("build", "a", "build")
        self.waiting("build.build")
        self.capacity(10, 9000)
        self.started("build.build")
        self.submit("headless", "b", "check", "--headless", split=False)
        self.capacity(10, 20000)
        self.waiting("headless")  # Memory promised to the build stays reserved, whatever the current sample.
        self.finish("build")
        self.started("headless")
        self.capacity(1, 20000)
        self.submit("menu", "c", "check", "--menu")
        self.waiting("menu.build")
        self.capacity(9, 20000)
        self.started("menu.build")
        self.finish("headless")
        self.finish("menu")
        # Too tight to share. The first in line still runs, alone and without imposed limits.
        self.capacity(0, 100)
        self.submit("tight", "a", "build")
        self.started("tight.build")
        self.submit("logic", "b", "check", "--logic")
        self.waiting("logic.logic")
        self.assertIn("too little spare capacity", self.finish("tight"))
        self.finish("logic")

    def test_user_editor_blocks_but_a_peer_job_does_not(self):
        self.submit("menu", "a", "check", "--menu", JOB_CHILD=str(self.probe))
        self.end("menu.build")
        self.started("menu.render")
        self.submit("prepare", "b", "prepare")
        self.started("prepare.prepare")  # The probe belongs to the admitted menu job.
        editor = subprocess.Popen([self.probe, "-n", "60", "127.0.0.1"], stdout=subprocess.DEVNULL)
        try:
            self.submit("logic", "c", "check", "--logic")
            self.end("prepare.prepare")
            self.waiting("logic.logic", "prepare.build")  # Later stages leave the user's editor alone too.
        finally:
            editor.kill()
            editor.wait()
        self.started("logic.logic", "prepare.build")
        pid = self.child("menu")
        self.finish("menu")
        self.finish("logic")
        self.end("prepare.build")
        self.waiting("prepare.render")  # The menu's leftover no longer belongs to a job.
        subprocess.run(["taskkill", "/f", "/pid", str(pid)], check=True, capture_output=True)
        self.started("prepare.render")
        self.finish("prepare")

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
        self.waiting("next.build")
        subprocess.run(["taskkill", "/f", "/pid", str(pid)], check=True, capture_output=True)
        self.started("next.build")
        self.finish("next")

    def test_failed_stage_cancels_the_rest(self):
        self.submit("full", "a", "check", JOB_CHILD=str(self.probe), JOB_CODE="7", JOB_FAIL=".headless")
        self.submit("menu", "b", "check", "--menu")
        self.end("full.build", "menu.build")
        self.started("full.headless")
        self.waiting("menu.render")
        pid = self.child("full")
        self.assertIn("exit 7", self.finish("full", 7))
        self.assertFalse(self.running(pid))
        self.assertFalse((self.out / "full.render.start").exists())
        self.submit("next", "a", "build")
        self.started("menu.render", "next.build")
        self.finish("next")
        self.finish("menu")
        self.assert_empty()

    def test_cancelled_while_waiting_for_a_stage(self):
        self.submit("catalog", "a", "check", "--catalog")
        self.end("catalog.build")
        self.started("catalog.render")
        self.submit("menu", "b", "check", "--menu", JOB_CHILD=str(self.probe))
        self.end("menu.build")
        pid = self.child("menu")
        self.waiting("menu.render")
        self.submit("same", "b", "build")
        self.waiting("same.build")
        self.clients["menu"].kill()
        self.started("same.build")
        self.assertFalse(self.running(pid))
        self.finish("same")
        self.submit("ended", "b", "check", "--menu")
        self.end("ended.build")
        self.waiting("ended.render")
        pid = (self.out / "ended.build.start").read_text().split()[2]
        subprocess.run(["taskkill", "/f", "/pid", pid], check=True, capture_output=True)
        self.clients["ended"].communicate(timeout=20)
        self.assertNotEqual(self.clients["ended"].returncode, 0)
        # A wait that takes too long ends the job, not the renderer in front of it.
        self.settings(limit=.5)
        self.submit("late", "c", "check", "--menu")
        self.end("late.build")
        output, _ = self.clients["late"].communicate(timeout=20)
        self.assertEqual(self.clients["late"].returncode, 1, output)
        self.assertIn("did not start the render stage", output)
        self.assertFalse((self.out / "late.render.start").exists())
        self.finish("catalog")
        self.assert_empty()

    def test_stages_out_of_order_are_refused(self):
        make_checkout(self.work / "a")
        env = dict(os.environ, JOB_OUT=str(self.out), JOB_NAME="odd", JOB_STAGES="render build", JOB_SECONDS="0",
                   PYTHONDONTWRITEBYTECODE="1")
        for variable in ("UE_59_ROOT", "DORBIT_WORKERS"):
            env.pop(variable, None)
        result = subprocess.run([sys.executable, self.work / "driver.py", "new", "odd", "--", sys.executable,
                                 self.work / "a/Unreal/trial.py", "check", "--menu"], env=env, capture_output=True, text=True)
        self.assertEqual(result.returncode, 1)
        self.assertIn("The build stage is out of order", result.stderr)
        self.assertFalse((self.out / "odd.build.start").exists())
        self.assert_empty()

    def test_real_launch_code_overlaps_without_unreal(self):
        """Run this checkout's trial.py and scene_cache.py with the real digests. Only their processes are fake."""
        if lane.unreviewed(ROOT, CODE, REVIEWED):
            self.skipTest("Changed launch code runs alone until reviewed")
        for name, script, args in (("menu", "Unreal/trial.py", ["check", "--menu"]),
                                   ("prepare", "tools/scene_cache.py", ["prepare"])):
            root = self.work / name
            for folder in ("Unreal", "tools"):
                (root / folder).mkdir(parents=True)
                for path in (ROOT / folder).glob("*.py"):
                    shutil.copyfile(path, root / folder / path.name)
            shutil.copytree(ROOT / "Unreal/Tools", root / "Unreal/Tools", ignore=shutil.ignore_patterns("__pycache__"))
            (root / "Unreal/Content/Trial").mkdir(parents=True)
            trial = root / "Unreal/trial.py"
            main = 'if __name__ == "__main__":\n    main()'
            text = trial.read_text(encoding="utf-8")
            self.assertIn(main, text)
            trial.write_text(text.replace(main, FAKE_UNREAL + main), encoding="utf-8")
            env = dict(os.environ, JOB_OUT=str(self.out), JOB_NAME=name, PYTHONDONTWRITEBYTECODE="1", LOCALAPPDATA=str(self.work))
            for variable in ("UE_59_ROOT", "DORBIT_WORKERS"):
                env.pop(variable, None)
            before = self.tickets()
            self.clients[name] = subprocess.Popen(
                [sys.executable, self.work / "driver.py", "new", name, "--", sys.executable, root / script, *args],
                env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            self.until(lambda: self.tickets() - before, f"{name} to join")
        for client in self.clients.values():
            output, _ = client.communicate(timeout=60)
            self.assertEqual(client.returncode, 0, output)
        spans = {f"{job} {kind}": (float(begin), float(end), workers) for job, kind, begin, end, workers in
                 (line.split() for line in (self.out / "events").read_text().splitlines())}
        self.assertEqual(set(spans), {"menu Build", "menu DorbitMenu", "prepare export_scene.py", "prepare Build", "prepare Import"})

        def overlap(left, right):
            return min(spans[left][1], spans[right][1]) - max(spans[left][0], spans[right][0])

        self.assertGreater(overlap("prepare export_scene.py", "menu Build"), 0)
        self.assertGreater(overlap("prepare Build", "menu DorbitMenu"), 0)
        self.assertLess(overlap("menu Build", "prepare Build"), 0)
        self.assertLess(overlap("menu DorbitMenu", "prepare Import"), 0)
        self.assertNotIn("None", [workers for _, _, workers in spans.values()])
        self.assertTrue((self.work / "prepare/Unreal/Saved/TrialImport.json").is_file())

    def test_killed_owner_releases_the_queue_with_its_process_tree(self):
        self.submit("perf", JOB_CHILD=str(self.probe))
        pid = self.child("perf")
        self.submit("build", "a", "build")
        self.waiting("build.build")
        self.clients["perf"].kill()
        self.started("build.build")
        self.assertFalse(self.running(pid))
        self.finish("build")
        self.assertFalse((self.out / "perf.end").exists())
        self.assert_empty()

    def test_timeout_and_missing_command_leave_no_ticket(self):
        self.submit("perf")
        self.started("perf")
        self.settings(limit=.5)
        self.submit("late", "a", "build", queued=False)
        output, _ = self.clients["late"].communicate(timeout=20)
        self.assertEqual(self.clients["late"].returncode, 75, output)
        self.assertIn("gave up", output)
        self.assertFalse((self.out / "late.build.start").exists())
        self.finish("perf")
        missing = subprocess.run([sys.executable, self.work / "driver.py", "new", "missing", "--", "no-such-command"],
                                 capture_output=True)
        self.assertEqual(missing.returncode, 1)
        self.assert_empty()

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
