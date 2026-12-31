"""Machine-wide FIFO for Dorbit Unreal jobs: lane.py LABEL -- COMMAND [ARGS...]

Jobs start in ticket order across all worktrees. Reviewed trial.py builds and checks in separate
checkouts may overlap within the CPU and memory reserves. Every other command runs alone.
Waits while the user plays Dorbit or runs an editor. Exit code 75 means the wait took too long
and nothing was run. Use lane.py --explain -- COMMAND to see how a job is classified.
"""
import ast
import ctypes
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

# Install one copy outside all checkouts. It never imports or executes code from a worktree itself.
# A ticket is the only lock. Its owner adds a .run claim once admitted. Older launchers ignore claims,
# wait for every earlier ticket and never write one, so an earlier ticket without a claim blocks us.
QUEUE = Path(__file__).with_name("lane-queue")
BUSY = ("dorbit.exe", "dorbit-win64-shipping.exe", "unrealeditor.exe", "unrealeditor-cmd.exe",
        "unrealbuildtool.exe", "shadercompileworker.exe")
LIMIT_SECONDS = 3 * 3600
POLL_SECONDS = 3
RESERVE_CORES, RESERVE_MIB = 2, 6000

# Minimum CPU and free MiB estimates, in addition to the desktop reserve. trial_wave.py shares these.
COST = {"python": (1, 512), "logic": (1, 1536), "build": (2, 4096),
        "headless": (2, 5120), "render": (3, 7168), "exclusive": (3, 7168)}
LIMIT = {"python": 3, "logic": 1, "build": 1, "headless": 1, "render": 1, "exclusive": 1}
MAX_JOBS, MAX_WORKERS = 4, 8

# Task modes with a fixed time step or no rendering. All but --logic build first, under UBT's own mutex.
CHECKS = {
    "--logic": ("logic", ()),
    "--headless": ("headless", ("check_headless",)),
    "--preview": ("render", ("check_preview",)),
    "--menu-pages": ("render", ("check_preview",)),
    "--menu": ("render", ("check_menu",)),
    "--catalog": ("render", ("check_catalog",)),
    "--motion": ("render", ("check_motion",)),
    "--route-motion": ("render", ("check_editor_journey", "check_journey")),
}
LAUNCHERS = ("main", "run", "engine_dir", "build", "editor_job")
# Digests of the functions and helper files that decide what these tasks start. A checkout with other
# code runs alone until someone reviews it and adds the digest printed by --explain.
REVIEWED = frozenset("""
    5d93d7c09e68db4f 47a8eb8ef185657e 369da91b6827f1e5 b7df713b8567a5e0 56efad1ebc4affec
    6eecbc15722a8bea 2980613c2d0c47f7 8407b0bec5c54f41 967348f9cc300a29 3d02e4e06a80d163
    7fbebd566377e60a 7c45e0ff65fb32f3 fd60f231e7552e96 d95258f603e20983
""".split())


def trial_role(args):
    """Return the role and mode-specific functions of a trial.py task. None means it runs alone."""
    if args == ["build"]:
        return "build", ()
    if len(args) < 2 or args[0] != "check" or args[1] not in CHECKS:
        return None
    pages = args[2:]
    if args[1] == "--menu-pages":
        valid = pages and len(set(pages)) == len(pages) and all(re.fullmatch("[A-Za-z]+", page) for page in pages)
    else:
        valid = not pages
    return CHECKS[args[1]] if valid else None


def digest(name, text):
    return hashlib.sha256(f"{name}\n{text}".encode()).hexdigest()[:16]


def unreviewed(root, functions):
    # Read as text only. Comments count as changes, which keeps this independent of the Python version.
    source = (root / "Unreal/trial.py").read_text(encoding="utf-8")
    found = {node.name: ast.get_source_segment(source, node)
             for node in ast.parse(source).body if isinstance(node, ast.FunctionDef)}
    parts = {name: found.get(name, "") for name in (*LAUNCHERS, *functions)}
    for name in ("Unreal/quick_checks.py", "tools/background.py"):
        parts[name] = (root / name).read_text(encoding="utf-8")
    return [f"{name}:{digest(name, text)}" for name, text in parts.items() if digest(name, text) not in REVIEWED]


def classify(command):
    """Return role, checkout and the reason for running alone. Labels never matter."""
    def alone(reason):
        return "exclusive", None, reason

    program, *args = command
    name = Path(program).name.lower().removesuffix(".exe")
    if name == "py" and args and re.fullmatch(r"-3(\.\d+)?", args[0]):
        args = args[1:]
    if name not in ("py", "python") or not args or Path(args[0]).name.lower() != "trial.py":
        return alone("not a direct trial.py task")
    task = trial_role(args[1:])
    if not task:
        return alone("exclusive or unknown task")
    if "UE_59_ROOT" in os.environ:
        return alone("custom engine")  # A second engine would have its own build mutex.
    if not re.fullmatch("[1-9][0-9]*", os.environ.get("DORBIT_WORKERS", "1")):
        return alone("invalid DORBIT_WORKERS")
    try:
        script = Path(os.path.realpath(args[0], strict=True))
        root = script.parents[1]
        if script != root / "Unreal/trial.py":
            return alone("unexpected trial.py location")
        for folder in ("Binaries", "Config", "Content", "Content/Trial", "DerivedDataCache", "Intermediate",
                       "Saved", "Source"):
            path = root / "Unreal" / folder
            if Path(os.path.realpath(path)) != path:
                return alone(f"linked {folder} folder")
        changed = unreviewed(root, task[1])
    except (OSError, ValueError, SyntaxError) as error:
        return alone(f"cannot inspect checkout: {error}")
    if changed:
        return alone("unreviewed launch code " + " ".join(changed))
    return task[0], os.path.normcase(root), None


if os.name == "nt":
    from ctypes import wintypes as wt
    KERNEL = ctypes.WinDLL("kernel32", use_last_error=True)
    KERNEL.OpenProcess.restype = KERNEL.CreateJobObjectW.restype = KERNEL.OpenJobObjectW.restype = wt.HANDLE
    KERNEL.CloseHandle.argtypes = [wt.HANDLE]

    class JobLimits(ctypes.Structure):
        # JOBOBJECT_EXTENDED_LIMIT_INFORMATION. Only LimitFlags is set.
        _fields_ = [
            ("time_limits", ctypes.c_int64 * 2), ("flags", wt.DWORD), ("working_set", ctypes.c_size_t * 2),
            ("process_count", wt.DWORD), ("affinity", ctypes.c_size_t), ("priority", wt.DWORD),
            ("scheduling", wt.DWORD), ("io_counters", ctypes.c_uint64 * 6), ("memory", ctypes.c_size_t * 4),
        ]

    class JobUsage(ctypes.Structure):
        # JOBOBJECT_BASIC_ACCOUNTING_INFORMATION
        _fields_ = [("times", ctypes.c_int64 * 4), ("faults", wt.DWORD), ("total", wt.DWORD),
                    ("active", wt.DWORD), ("terminated", wt.DWORD)]


def alive(pid):
    """Is this still a queue client? A reused process ID must not hold a dead ticket forever."""
    process = KERNEL.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
    if not process:
        return False
    try:
        code, size, path = wt.DWORD(), wt.DWORD(32768), ctypes.create_unicode_buffer(32768)
        if KERNEL.GetExitCodeProcess(wt.HANDLE(process), ctypes.byref(code)) and code.value != 259:
            return False
        named = KERNEL.QueryFullProcessImageNameW(wt.HANDLE(process), 0, path, ctypes.byref(size))
        return not named or Path(path.value).name.lower().startswith("python")
    finally:
        KERNEL.CloseHandle(process)


def discard(path):
    # Another client may be reading the file. A leftover is cleaned up once its owner is gone.
    for _ in range(20):
        try:
            path.unlink(missing_ok=True)
            return
        except PermissionError:
            time.sleep(.05)


def tickets():
    """Live tickets in FIFO order."""
    live = []
    for ticket in sorted(QUEUE.glob("*.ticket")):
        try:
            pid = int(ticket.stem.split("-")[1])
        except (IndexError, ValueError):
            continue
        if alive(pid):
            live.append(ticket)
        else:
            discard(ticket)
    for leftover in (*QUEUE.glob("*.run"), *QUEUE.glob("*.tmp")):
        if not leftover.with_suffix(".ticket").exists():
            discard(leftover)
    return live


def label(ticket):
    try:
        return ticket.read_text(errors="replace")
    except OSError:
        return "?"


def read_claim(ticket):
    try:
        return json.loads(ticket.with_suffix(".run").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None


def foreign(peers):
    """Unreal processes outside the job objects of admitted tickets, such as the user's editor."""
    listing = subprocess.run(["tasklist", "/fo", "csv", "/nh"], capture_output=True, text=True, errors="replace")
    rows = re.findall(r'^"([^"]+)","(\d+)"', listing.stdout, re.MULTILINE)
    if listing.returncode or not rows:
        return ["unknown processes"]
    found = [(name.lower(), int(pid)) for name, pid in rows if name.lower() in BUSY]
    jobs = [KERNEL.OpenJobObjectW(4, False, job_name(peer)) for peer in peers] if found else []  # JOB_OBJECT_QUERY
    jobs = [job for job in jobs if job]

    def owned(pid):
        process = KERNEL.OpenProcess(0x1000, False, pid)
        if not process:
            return False
        try:
            inside = wt.BOOL()
            return any(KERNEL.IsProcessInJob(wt.HANDLE(process), wt.HANDLE(job), ctypes.byref(inside)) and inside.value
                       for job in jobs)
        finally:
            KERNEL.CloseHandle(process)

    try:
        return sorted({name for name, pid in found if not owned(pid)})
    finally:
        for job in jobs:
            KERNEL.CloseHandle(job)


def idle_cores():
    if os.name != "nt":
        return os.cpu_count() or 1

    def sample():
        idle, kernel, user = (ctypes.c_uint64() for _ in range(3))
        if not KERNEL.GetSystemTimes(ctypes.byref(idle), ctypes.byref(kernel), ctypes.byref(user)):
            raise OSError("Cannot sample CPU usage")
        return idle.value, kernel.value + user.value

    cores = os.cpu_count() or 1
    idle, total = sample()
    time.sleep(.4)
    later, end = sample()
    return min(cores, cores * (later - idle) // max(1, end - total))


def available_mib():
    # MEMORYSTATUSEX: length and load, then total and available physical bytes.
    status = (ctypes.c_uint64 * 8)()
    status[0] = ctypes.sizeof(status)
    if not KERNEL.GlobalMemoryStatusEx(ctypes.byref(status)):
        raise OSError("Cannot measure free memory")
    return status[2] >> 20


def capacity():
    return max(0, idle_cores() - RESERVE_CORES), available_mib() - RESERVE_MIB


def decide(ticket, command):
    """Return a claim to start now, or None and what we are waiting for."""
    peers = {}
    for other in tickets():
        if other != ticket:
            claim = read_claim(other)
            if claim:
                peers[other] = claim
            elif other.name < ticket.name:
                return None, f"behind {label(other)}"
    role, checkout, reason = "exclusive", None, None
    if not any(claim["role"] == "exclusive" for claim in peers.values()):
        role, checkout, reason = classify(command)
    running = list(peers.values())
    if peers and (role == "exclusive" or len(peers) >= MAX_JOBS or checkout in [c["checkout"] for c in running] or
                  [c["role"] for c in running].count(role) >= LIMIT[role]):
        return None, f"behind {label(next(iter(peers)))}"
    busy = foreign(peers)
    if busy:
        return None, f"waiting for {busy}"
    cores, memory = capacity()
    if memory < 0:
        return None, "waiting for free memory"
    claim = {"role": role, "checkout": checkout, "reason": reason, "beside": {peer.name: label(peer) for peer in peers}}
    if role != "exclusive":
        # New jobs have not reached their peak yet. Keep the whole group within what was free
        # before its first job, and check the current load as well.
        cpu, mib = COST[role]
        budget = [min(c["budget"][i] for c in running) for i in (0, 1)] if peers else [cores, memory]
        if (cpu > min(cores, budget[0] - sum(c["cpu"] for c in running)) or
                mib > min(memory, budget[1] - sum(c["mib"] for c in running))):
            if peers:
                return None, "waiting for spare CPU or memory"
            # The first job in line always starts under the original rules.
            return dict(claim, role="exclusive", reason="too little spare capacity to share"), None
        ceiling = min(MAX_WORKERS, int(os.environ.get("DORBIT_WORKERS", MAX_WORKERS)))
        workers = min(ceiling, max(cpu, budget[0] - sum(c["workers"] for c in running)))
        claim.update(cpu=cpu, mib=mib, budget=budget, workers=workers)
    return claim, None


def admit(ticket, command):
    claim, why = decide(ticket, command)
    if not claim:
        return None, why
    path = ticket.with_suffix(".run")
    draft = ticket.with_suffix(".tmp")
    draft.write_text(json.dumps(claim), encoding="utf-8")
    os.replace(draft, path)
    # An earlier ticket may have appeared or started since we looked. Only the later one backs off.
    for other in tickets():
        if other.name < ticket.name and other.name not in claim["beside"]:
            discard(path)
            return None, f"behind {label(other)}"
    return claim, None


def job_name(ticket):
    return f"Local\\DorbitLane-{ticket.stem}"


def set_limits(job, flags):
    limits = JobLimits(flags=flags)
    if not KERNEL.SetInformationJobObject(wt.HANDLE(job), 9, ctypes.byref(limits), ctypes.sizeof(limits)):
        raise ctypes.WinError(ctypes.get_last_error())


def run(command, ticket, claim):
    """Run in a job object, which identifies the job's processes and stops them if we are killed."""
    shared = claim["role"] != "exclusive"
    env = dict(os.environ, DORBIT_WORKERS=str(claim["workers"])) if shared else None
    job = KERNEL.CreateJobObjectW(None, job_name(ticket))
    if not job:
        raise ctypes.WinError(ctypes.get_last_error())
    set_limits(job, 0x2800)  # KILL_ON_JOB_CLOSE | BREAKAWAY_OK
    process, stop = None, True
    try:
        process = subprocess.Popen(command, env=env, creationflags=4)  # CREATE_SUSPENDED until it is in the job
        handle = wt.HANDLE(int(process._handle))
        if not KERNEL.AssignProcessToJobObject(wt.HANDLE(job), handle):
            raise ctypes.WinError(ctypes.get_last_error())
        if ctypes.WinDLL("ntdll").NtResumeProcess(handle):
            raise OSError("Cannot resume the queued command")
        code = process.wait()
        # A timed out build can leave compilers behind. Other commands keep their detached children, as before.
        stop = shared and code != 0
        return code
    finally:
        if stop:
            KERNEL.TerminateJobObject(wt.HANDLE(job), 1)
            if process and process.poll() is None:
                process.kill()
            usage, deadline = JobUsage(), time.monotonic() + 30
            while (KERNEL.QueryInformationJobObject(wt.HANDLE(job), 1, ctypes.byref(usage), ctypes.sizeof(usage), None)
                   and usage.active and time.monotonic() < deadline):
                time.sleep(.05)
        else:
            set_limits(job, 0x800)
        KERNEL.CloseHandle(job)


def main():
    if len(sys.argv) < 4 or sys.argv[2] != "--":
        sys.exit(__doc__)
    name, command = sys.argv[1], sys.argv[3:]
    if name == "--explain":
        role, checkout, reason = classify(command)
        print(json.dumps({"role": role, "checkout": checkout, "reason": reason}, indent=2))
        return 0
    if Path(__file__).resolve().with_name("trial_queue.py").exists():
        sys.exit("Install this launcher outside the checkout. A copy per worktree would split the queue.")
    QUEUE.mkdir(exist_ok=True)
    ticket = QUEUE / f"{time.time_ns()}-{os.getpid()}.ticket"
    ticket.write_text(name)
    begin, said = time.time(), None
    try:
        while True:
            claim, why = admit(ticket, command)
            if claim:
                break
            if why != said:
                print(f"[lane] {name}: {why}", flush=True)
                said = why
            if time.time() - begin > LIMIT_SECONDS:
                print("[lane] gave up", flush=True)
                return 75
            time.sleep(POLL_SECONDS)
        if claim["role"] == "exclusive":
            detail = f"alone, {claim['reason']}" if claim["reason"] else "alone"
        else:
            detail = f"{claim['role']} with {claim['workers']} workers"
            if claim["beside"]:
                detail += " beside " + ", ".join(claim["beside"].values())
        print(f"[lane] {name}: start after {time.time() - begin:.0f} s ({detail})", flush=True)
        started = time.time()
        code = run(command, ticket, claim)
        print(f"[lane] {name}: exit {code} after {time.time() - started:.0f} s", flush=True)
        return code
    finally:
        discard(ticket.with_suffix(".tmp"))
        discard(ticket.with_suffix(".run"))
        discard(ticket)


if __name__ == "__main__":
    sys.exit(main())
