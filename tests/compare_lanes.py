"""Run the same synthetic jobs through two launchers in private temporary queues and compare the timelines.

compare_lanes.py CHECKOUT PREVIOUS_LANE NEW_LANE [RESULT.json]
Jobs only sleep. No Unreal, no live queue. Capacity is fixed so that the workstation's own load has no effect.
"""
import json, os, pathlib, subprocess, sys, tempfile, time

ROOT, PREVIOUS, NEW = (pathlib.Path(a).resolve() for a in sys.argv[1:4])
SECONDS = {"prepare": 5, "build": 5, "headless": 4, "render": 8, "exclusive": 5}
# Stage lists describe what each task does. Both launchers get the same scripts.
PLANS = {"prepare": "prepare build render", "check": "build headless render", "check --catalog": "build render",
         "check --motion": "build render", "check --route-motion": "build render", "check --menu": "build render", "": "exclusive"}
WORKLOADS = {
    "prepare beside a catalog": ["check --catalog", "prepare"],
    "two rendering checks": ["check --menu", "check --catalog"],
    "six mixed jobs": ["", "check --catalog", "prepare", "check --motion", "check", "check --route-motion"],
}
JOB = """import ctypes, json, os, pathlib, sys, time
import quick_checks
def main(): pass
def run(): pass
def build(): 'calls stage'
if __name__ == "__main__":
    kernel, seconds = ctypes.windll.kernel32, json.loads(os.environ["CMP_SECONDS"])
    for stage in os.environ["CMP_PLAN"].split():
        if stage != "exclusive": quick_checks.stage(stage)
        if stage == "build":  # Stands in for UnrealBuildTool -WaitMutex.
            mutex = kernel.CreateMutexW(None, False, os.environ["CMP_MUTEX"]); kernel.WaitForSingleObject(mutex, -1)
        begin = time.time(); time.sleep(seconds[stage]); end = time.time()
        if stage == "build": kernel.ReleaseMutex(mutex)
        with open(os.environ["CMP_LOG"], "a") as log: log.write(json.dumps([os.environ["CMP_NAME"], stage, begin, end]) + "\\n")
"""
DRIVER = """import pathlib, sys
sys.path.insert(0, str(pathlib.Path(__file__).parent))
import lane
class Everything:
    def __contains__(self, digest): return True  # The synthetic checkouts stand in for reviewed ones.
lane.REVIEWED = lane.WHOLE = Everything()
lane.BUSY, lane.POLL_SECONDS, lane.capacity = ("no-such-process.exe",), .2, lambda: (10, 20000)
sys.exit(lane.main())
"""


def measure(launcher, tasks, work):
    work.mkdir()
    (work / "lane.py").write_bytes(launcher.read_bytes())
    (work / "driver.py").write_text(DRIVER)
    log, clients = work / "log", []
    for number, task in enumerate(tasks):
        root = work / f"tree{number}"
        for name in ("Unreal/quick_checks.py", "tools/background.py", "Unreal/radio_bank.py", "tools/export_scene.py", "tools/scene_cache.py"):
            (root / name).parent.mkdir(parents=True, exist_ok=True)
            (root / name).write_bytes((ROOT / name).read_bytes())
        (root / "Unreal/trial.py").write_text(JOB)
        (root / "perf.py").write_text(JOB)
        (root / "quick_checks.py").write_bytes((ROOT / "Unreal/quick_checks.py").read_bytes())
        name = f"{number + 1} {task or 'benchmark'}"
        env = dict(os.environ, CMP_LOG=str(log), CMP_NAME=name, CMP_PLAN=PLANS[task], CMP_SECONDS=json.dumps(SECONDS),
                   CMP_MUTEX=f"Local\\{work.parent.name}-{work.name}", PYTHONDONTWRITEBYTECODE="1")
        for variable in ("UE_59_ROOT", "DORBIT_WORKERS", "DORBIT_STAGES"):
            env.pop(variable, None)
        clients.append(subprocess.Popen([sys.executable, work / "driver.py", name, "--", sys.executable,
                                         root / ("Unreal/trial.py" if task else "perf.py"), *task.split()],
                                        env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, creationflags=0x4000))
        while len(list((work / "lane-queue").glob("*.ticket"))) < 1 or sum(1 for _ in work.glob("lane-queue/*.ticket")) + (
                len({json.loads(l)[0] for l in log.read_text().splitlines()}) if log.exists() else 0) < number + 1:
            time.sleep(.02)
            if clients[-1].poll() is not None: break
    output = [c.communicate(timeout=300)[0] for c in clients]
    if any(c.returncode for c in clients): sys.exit("\n".join(output))
    rows = sorted((json.loads(l) for l in log.read_text().splitlines()), key=lambda r: r[2])
    start = rows[0][2]
    rows = [[n, s, round(b - start, 2), round(e - start, 2)] for n, s, b, e in rows]
    overlap, bad = 0, []
    for i, (n, s, b, e) in enumerate(rows):
        for m, t, c, d in rows[i + 1:]:
            shared = min(e, d) - max(b, c)
            if n != m and shared > 0:
                overlap += shared
                if s == t or "exclusive" in (s, t) or {s, t} == {"headless", "render"}: bad.append([n, s, m, t])
    return {"makespan": max(r[3] for r in rows), "overlap": round(overlap, 2), "violations": bad, "stages": rows, "launcher_output": output}


if __name__ == "__main__":
    from concurrent.futures import ThreadPoolExecutor
    with tempfile.TemporaryDirectory(prefix="lane-compare-", ignore_cleanup_errors=True) as folder, ThreadPoolExecutor(6) as pool:
        jobs = {(w, v): pool.submit(measure, l, tasks, pathlib.Path(folder) / f"{i}{v}") for i, (w, tasks) in enumerate(WORKLOADS.items())
                for v, l in (("previous", PREVIOUS), ("staged", NEW))}
        results = {w: {v: jobs[w, v].result() for v in ("previous", "staged")} for w in WORKLOADS}
    for workload, pair in results.items():
        print(f"\n{workload}")
        for version, r in pair.items():
            print(f"  {version}: last stage ends at {r['makespan']} s, overlap {r['overlap']} s, violations {r['violations']}")
            for name, stage, begin, end in r["stages"]:
                print(f"    {begin:6.2f} - {end:6.2f}  {stage:9} {name}")
    if len(sys.argv) > 4: pathlib.Path(sys.argv[4]).write_text(json.dumps(results, indent=1))
