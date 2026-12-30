"""Share one existing FIFO slot among compatible jobs from independent worktrees."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import ctypes
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools import trial_queue
from Unreal import import_cache, quick_checks, radio_bank, trial

# Minimum CPU and free MiB estimates, in addition to the desktop reserve.
COST = {"python": (1, 512), "logic": (1, 1536), "build": (2, 4096),
        "headless": (2, 5120), "render": (3, 7168), "exclusive": (3, 7168)}
LIMIT = {"python": 3, "logic": 1, "build": 1, "headless": 1, "render": 1, "exclusive": 1}
SMALL_TESTS = ("test_import_cache", "test_agent_workloads", "test_service_probe", "test_unreal_trial")


def classify(args):
    if args and args[0] == "python" and len(args) == 2 and args[1] in SMALL_TESTS:
        return "python"
    if "--then" in args or trial_queue.stages(args) != [args]:
        raise ValueError("Use one task per job")
    if args == ["check", "--logic"]:
        return "logic"
    if args == ["check", "--headless"]:
        return "headless"
    if args == ["build"]:
        return "build"
    # Fail closed for new and ambiguous options, including argparse abbreviations.
    if args in (["check", "--preview"], ["check", "--menu"], ["check", "--catalog"]):
        return "render"
    if args[:2] == ["check", "--menu-pages"]:
        if not args[2:] or set(args[2:]) - set(trial.PREVIEW_PAGES) or len(set(args[2:])) != len(args[2:]):
            raise ValueError("Expected distinct station page names")
        return "render"
    return "exclusive"


def capacity():
    cores = os.cpu_count() or 1
    if os.name == "nt":
        def sample():
            idle, kernel, user = (ctypes.c_uint64() for _ in range(3))
            if not ctypes.windll.kernel32.GetSystemTimes(
                    ctypes.byref(idle), ctypes.byref(kernel), ctypes.byref(user)):
                raise OSError("Cannot sample CPU usage")
            return idle.value, kernel.value + user.value
        idle, total = sample()
        time.sleep(.4)
        later, end = sample()
        cores = min(cores, cores * (later - idle) // max(1, end - total))
    return max(0, cores - 2), quick_checks.available_mib() - 6000


def select(jobs, cores, memory):
    """Keep order within each checkout and never pass an exclusive job."""
    chosen, roles, visited = [], [], set()
    for index, (root, *args) in enumerate(jobs):
        role = classify(args)
        if role == "exclusive" and chosen:
            break
        key = os.path.normcase(root)
        if key in visited:
            continue
        visited.add(key)
        cpu, mib = COST[role]
        if mib > memory or cpu > cores or roles.count(role) >= LIMIT[role]:
            if not chosen:
                break
            continue
        chosen.append(index)
        roles.append(role)
        cores -= cpu
        memory -= mib
        if role == "exclusive" or len(chosen) == 4:
            break
    heavy = sum(role not in ("logic", "python") for role in roles)
    # Share the remaining headroom across simultaneous editor and build processes.
    extra = min(cores, max(0, memory) // 1536)
    workers = min(8, int(os.environ.get("DORBIT_WORKERS", "8")), 2 + extra // max(1, heavy))
    if workers < 1:
        raise ValueError("DORBIT_WORKERS must be positive")
    return chosen, workers


def git(root, *args):
    return subprocess.check_output(["git", "-C", root, *args], text=True, timeout=30).strip()


def prepared(root, revision):
    if (git(root, "rev-parse", "HEAD") != revision or
            git(root, "status", "--porcelain", "--untracked-files=normal")):
        return False
    project = root / "Unreal"
    cache = project / "Saved/TrialImport.json"
    assets = project / "Content/Trial"
    # Dialogue is staged separately and isn't covered by the import fingerprint.
    if not cache.is_file() or not radio_bank.ready(assets / "Data/Radio"):
        return False
    current = import_cache.inputs(project, root / "build/ue59/scene", trial.engine_dir())
    return import_cache.changes(cache, current, assets) == []


def resolve(plan):
    """Only use explicitly dedicated pool entries. Never checkout, reset or copy anything."""
    pool = list(dict.fromkeys(Path(p).resolve() for p in plan.get("pool", [])))
    ready = []
    revision = None
    jobs = []
    for job in plan["jobs"]:
        if not isinstance(job, list) or len(job) < 2 or not all(isinstance(s, str) and s for s in job):
            raise ValueError("Expected [worktree, task, ...] per job")
        root, *args = job
        role = classify(args)
        if root == "@pool":
            if args[0] != "check":
                raise ValueError("Pool entries can only run check")
            if revision is None:
                revision = git(ROOT, "rev-parse", "HEAD")
                ready = [p for p in pool if (p / ".git").exists() and prepared(p, revision)]
                if not ready:
                    raise ValueError("No clean, prepared pool entry at " + revision)
            root = ready.pop(0)
            ready.append(root)
        else:
            root = Path(root).resolve(strict=True)
        if not (root / "Unreal/trial.py").is_file() or not (root / "Unreal/quick_checks.py").is_file():
            raise ValueError(f"Expected a Dorbit checkout with quick checks at {root}")
        if role == "python":
            suite = root / "tests" / (args[1] + ".py")
            if not suite.is_file():
                raise ValueError(f"Missing test suite: {suite}")
        jobs.append([str(root), *args])
    if not jobs:
        raise ValueError("Empty plan")
    return jobs


def launch(job, workers):
    root, *args = job
    role = classify(args)
    if role == "python":
        command = ["-m", "unittest", "discover", "-s", "tests", "-p", args[1] + ".py"]
    else:
        script = "tools/scene_cache.py" if args[0] == "prepare" else "Unreal/trial.py"
        command = [script, *args]
    print(f"[{root}] {args} workers={workers}", flush=True)
    env = dict(os.environ, DORBIT_WORKERS=str(workers))
    try:
        return subprocess.run([sys.executable, *command], cwd=root, env=env).returncode
    except OSError as error:
        print(f"[{root}] {args} failed to start: {error}", file=sys.stderr)
        return 1


def admit(jobs, retries=0):
    for attempt in range(retries + 1):
        if attempt:
            time.sleep(1)
        cores, memory = capacity()
        indices, workers = select(jobs, cores, memory)
        if indices:
            return indices, workers
    role = classify(jobs[0][1:])
    cpu, mib = COST[role]
    print(f"Cannot start {role}. Need {cpu} idle CPUs and {mib} MiB, "
          f"have {cores} CPUs and {max(0, memory)} MiB after desktop reserves.", file=sys.stderr)
    return [], workers


def wave(path):
    plan = json.loads(path.read_text(encoding="utf-8"))
    jobs = resolve(plan)
    indices, workers = admit(jobs, retries=2)
    if not indices:
        print("Save this remaining plan as JSON to resume.", file=sys.stderr)
        print(json.dumps(plan, indent=2), file=sys.stderr)
        return 75

    def run_job(index):
        job = jobs[index]
        code = launch(job, workers)
        print(f"[{job[0]}] {job[1:]} exit={code}", flush=True)
        return code

    with ThreadPoolExecutor(max_workers=len(indices)) as executor:
        results = list(executor.map(run_job, indices))
    if any(results):
        return next(code for code in results if code)
    plan["jobs"] = [job for i, job in enumerate(plan["jobs"]) if i not in indices]
    path.write_text(json.dumps(plan), encoding="utf-8")
    return 0


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("--lane", type=Path, default=os.environ.get("DORBIT_LANE"))
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args(argv)
    try:
        plan = json.loads(args.plan.read_text(encoding="utf-8-sig"))
        jobs = resolve(plan)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    if args.dry_run:
        indices, workers = admit(jobs)
        print(json.dumps({"next": [jobs[i] for i in indices], "workers": workers}, indent=2))
        return 0 if indices else 75
    if not args.lane or not args.lane.is_file():
        parser.error("Set --lane or DORBIT_LANE to the shared FIFO launcher")
    with tempfile.TemporaryDirectory(prefix="DorbitWave-") as work:
        state = Path(work) / "remaining.json"
        state.write_text(json.dumps(plan), encoding="utf-8")
        while plan["jobs"]:
            result = subprocess.run([sys.executable, args.lane.resolve(), "trial-wave", "--",
                                     sys.executable, Path(__file__).resolve(), "--worker", state])
            if result.returncode:
                return result.returncode
            remaining = json.loads(state.read_text(encoding="utf-8"))
            if len(remaining["jobs"]) >= len(plan["jobs"]):
                sys.exit("Launcher returned without running the wave")
            plan = remaining
    return 0


if __name__ == "__main__":
    if sys.argv[1:2] == ["--worker"]:
        sys.exit(wave(Path(sys.argv[2])))
    sys.exit(main())
