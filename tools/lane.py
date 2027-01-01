"""Machine-wide FIFO for Dorbit Unreal jobs: lane.py LABEL -- COMMAND [ARGS...]

Jobs start in ticket order across all worktrees. Reviewed trial.py tasks in separate checkouts may overlap
within the CPU and memory reserves. They hold one stage at a time, such as the build or the renderer, and
ask for the next one when they reach it. Every other command runs alone.
Waits while the user plays Dorbit or runs an editor. Exit code 75 means the wait took too long
and nothing was run. Use lane.py --explain -- COMMAND to see how a job is classified.
"""
import ast
from contextlib import contextmanager
import ctypes
import hashlib
import json
from multiprocessing.connection import Listener
import os
from pathlib import Path
import queue
import re
import subprocess
import sys
import threading
import time
import uuid

# Install one copy outside all checkouts. It never imports or executes code from a worktree itself.
# A ticket is the only lock. Its owner adds a .run claim once admitted and keeps both until the job ends.
# The claim's "uses" is the stage in progress, "waits" the one it needs next. A waiting job holds only its
# checkout, never a stage, CPU or memory, so admitted jobs cannot block each other in a cycle.
# Clients of earlier launchers see every claim as exclusive, and their claims are exclusive to us.
QUEUE = Path(__file__).with_name("lane-queue")
BUSY = ("dorbit.exe", "dorbit-win64-shipping.exe", "unrealeditor.exe", "unrealeditor-cmd.exe",
        "unrealbuildtool.exe", "shadercompileworker.exe")
LIMIT_SECONDS = 3 * 3600
POLL_SECONDS = 3
RESERVE_CORES, RESERVE_MIB = 2, 6000

# Minimum CPU and free MiB estimates, in addition to the desktop reserve. trial_wave.py shares these.
COST = {"python": (1, 512), "logic": (1, 1536), "prepare": (2, 4096), "build": (2, 4096),
        "headless": (2, 5120), "render": (3, 7168), "import": (3, 10240), "exclusive": (3, 7168)}
LIMIT = {"python": 3, "logic": 1, "prepare": 1, "build": 1, "headless": 1, "render": 1, "exclusive": 1}
MAX_JOBS, MAX_WORKERS = 4, 8
# One editor at a time. Editors share a Zen cache server that runs in the job of whichever started it, so
# background.py stops it with that editor, even while another one still uses it.
EDITORS = ("headless", "render")

# Tasks with a fixed time step or no rendering: the role if the whole task runs as one stage, its stages
# in order, and the functions and files that decide what it starts beyond LAUNCHERS.
# The scene export and voice bank use headless Godot and Git only. The import takes the renderer, but a full
# one peaked at 9.1 GiB in the editor alone. Its larger estimate is COST["import"].
PREPARE = ("exclusive", ("prepare", "build", "render"),
           ("prepare", "export", "import_assets",
            "Unreal/radio_bank.py", "tools/export_scene.py", "tools/scene_cache.py"))
TASKS = {
    ("build",): ("build", ("build",), ()),
    ("prepare",): PREPARE,
    ("prepare", "--full"): PREPARE,
    ("check",): ("exclusive", ("build", "headless", "render"), ("check", "check_headless")),
    ("check", "--logic"): ("logic", ("logic",), ()),
    ("check", "--headless"): ("headless", ("build", "headless"), ("check_headless",)),
    ("check", "--preview"): ("render", ("build", "render"), ("check_preview",)),
    ("check", "--menu"): ("render", ("build", "render"), ("check_menu",)),
    ("check", "--catalog"): ("render", ("build", "render"), ("check_catalog",)),
    ("check", "--motion"): ("render", ("build", "render"), ("check_motion",)),
    ("check", "--route-motion"): ("render", ("build", "render"), ("check_editor_journey", "check_journey")),
}
LAUNCHERS = ("main", "run", "engine_dir", "build", "editor_job", "Unreal/quick_checks.py", "tools/background.py")
# Digests of the code above. A checkout with other code runs alone until someone reviews it and adds the
# digest printed by --explain. REVIEWED code calls quick_checks.stage before each build and editor launch.
REVIEWED = frozenset("""
    5d93d7c09e68db4f 47a8eb8ef185657e 369da91b6827f1e5 57bccf181c390e49 a86c78cc48fe1d9e 236138289e7e949f
    d95258f603e20983 39b3f9f8ad1ba4fa 945fe758f0d27e6c f04cdc391610c505 8166d1167557a8b8 281f3421dfcce80c
    31183461c0743cf4 11d51c34053568d1 6eecbc15722a8bea 2980613c2d0c47f7 8407b0bec5c54f41 967348f9cc300a29
    3d02e4e06a80d163 7fbebd566377e60a 7c45e0ff65fb32f3
""".split())
# Checkouts from before stages. Each task holds one role throughout and builds under UBT's own mutex.
WHOLE = frozenset("""
    5d93d7c09e68db4f 47a8eb8ef185657e 369da91b6827f1e5 b7df713b8567a5e0 56efad1ebc4affec
    6eecbc15722a8bea 2980613c2d0c47f7 8407b0bec5c54f41 967348f9cc300a29 3d02e4e06a80d163
    7fbebd566377e60a 7c45e0ff65fb32f3 fd60f231e7552e96 d95258f603e20983
""".split())


def trial_task(args):
    """Return the whole role, stages and code of a trial.py task. None means it runs alone."""
    if args[:2] == ["check", "--menu-pages"]:
        pages = args[2:]
        valid = pages and len(set(pages)) == len(pages) and all(re.fullmatch("[A-Za-z]+", page) for page in pages)
        return TASKS["check", "--preview"] if valid else None
    return TASKS.get(tuple(args))


def digest(name, text):
    return hashlib.sha256(f"{name}\n{text}".encode()).hexdigest()[:16]


def unreviewed(root, code, accepted):
    # Read as text only. Comments count as changes, which keeps this independent of the Python version.
    source = (root / "Unreal/trial.py").read_text(encoding="utf-8")
    found = {node.name: ast.get_source_segment(source, node)
             for node in ast.parse(source).body if isinstance(node, ast.FunctionDef)}
    parts = {name: (root / name).read_text(encoding="utf-8") if "/" in name else found.get(name, "")
             for name in (*LAUNCHERS, *code)}
    return [f"{name}:{digest(name, text)}" for name, text in parts.items() if digest(name, text) not in accepted]


def classify(command):
    """Return the stages, checkout and the reason for not splitting or sharing. Labels never matter."""
    def alone(reason):
        return ["exclusive"], None, reason

    program, *args = command
    name = Path(program).name.lower().removesuffix(".exe")
    if name == "py" and args and re.fullmatch(r"-3(\.\d+)?", args[0]):
        args = args[1:]
    script = Path(args[0]).name.lower() if args else ""
    if name not in ("py", "python") or script not in ("trial.py", "scene_cache.py"):
        return alone("not a direct trial.py task")
    task = trial_task(args[1:])
    if not task or script == "scene_cache.py" and args[1] != "prepare":
        return alone("exclusive or unknown task")
    whole, stages, code = task
    if "UE_59_ROOT" in os.environ:
        return alone("custom engine")  # A second engine would have its own build mutex.
    if not re.fullmatch("[1-9][0-9]*", os.environ.get("DORBIT_WORKERS", "1")):
        return alone("invalid DORBIT_WORKERS")
    try:
        path = Path(os.path.realpath(args[0], strict=True))
        root = path.parents[1]
        if path != root / ("Unreal" if script == "trial.py" else "tools") / script:
            return alone(f"unexpected {script} location")
        folders = ["Unreal/" + folder for folder in ("Binaries", "Config", "Content/Trial/Data/Radio",
                                                     "DerivedDataCache", "Intermediate", "Saved", "Source")]
        if "prepare" in stages:
            folders.append("build/ue59/scene")
        for folder in folders:
            if Path(os.path.realpath(root / folder)) != root / folder:
                return alone(f"linked {folder} folder")
        checkout = os.path.normcase(root)
        changed = unreviewed(root, code, REVIEWED)
        if not changed:
            return list(stages), checkout, None
        if whole != "exclusive" and not unreviewed(root, code, WHOLE):
            return [whole], checkout, "launch code without stages"
    except (OSError, ValueError, SyntaxError) as error:
        return alone(f"cannot inspect checkout: {error}")
    return alone("unreviewed launch code " + " ".join(changed))


if os.name == "nt":
    from ctypes import wintypes as wt
    KERNEL = ctypes.WinDLL("kernel32", use_last_error=True)
    KERNEL.OpenProcess.restype = KERNEL.CreateJobObjectW.restype = KERNEL.OpenJobObjectW.restype = wt.HANDLE
    KERNEL.CreateMutexW.restype = wt.HANDLE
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
        claim = json.loads(ticket.with_suffix(".run").read_text(encoding="utf-8"))
    except FileNotFoundError:
        return None
    except (OSError, ValueError):
        claim = {}  # Admitted, but we cannot tell what it uses.
    return claim if "uses" in claim else {"uses": "exclusive", "waits": None, "alone": True, "checkout": None}


def publish(ticket, claim):
    draft = ticket.with_suffix(".tmp")
    draft.write_text(json.dumps(claim), encoding="utf-8")
    for attempt in range(20):
        try:
            os.replace(draft, ticket.with_suffix(".run"))
            return
        except PermissionError:  # An older client may be reading the previous claim.
            if attempt == 19:
                raise
            time.sleep(.05)


@contextmanager
def deciding():
    """Let one client at a time compare and update claims. Windows releases the mutex if its owner dies."""
    name = hashlib.sha256(os.path.normcase(QUEUE.resolve()).encode()).hexdigest()[:16]
    mutex = KERNEL.CreateMutexW(None, False, f"Local\\DorbitLane-{name}")
    if not mutex:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        if KERNEL.WaitForSingleObject(wt.HANDLE(mutex), 10000) not in (0, 0x80):  # WAIT_OBJECT_0, WAIT_ABANDONED
            raise TimeoutError("another client is deciding")
        try:
            yield
        finally:
            KERNEL.ReleaseMutex(wt.HANDLE(mutex))
    finally:
        KERNEL.CloseHandle(mutex)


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


def taken(stage, used):
    """Do the stages in use leave no room for this one?"""
    rivals = EDITORS if stage in EDITORS else (stage,)
    return sum(other in rivals for other in used) >= LIMIT[stage]


def allot(stage, ticket, peers, cost):
    """Return a claim on one stage now, or None and what we are waiting for."""
    running = {peer: claim for peer, claim in peers.items() if claim["uses"]}
    used = [claim["uses"] for claim in running.values()]
    for peer, claim in running.items():
        if claim["alone"] or stage == "exclusive" or taken(stage, [claim["uses"]]):
            return None, f"behind {label(peer)}"
    for peer, claim in peers.items():
        # Serve waiting stages in ticket order. Pass an earlier one only while another job holds its stage.
        # Once that is free, nothing later starts until the earlier job has enough CPU and memory.
        if claim["waits"] and peer.name < ticket.name and not taken(claim["waits"], used):
            return None, f"behind {label(peer)}"
    busy = foreign([ticket, *peers])
    if busy:
        return None, f"waiting for {busy}"
    cores, memory = capacity()
    if memory < 0:
        return None, "waiting for free memory"
    slot = {"uses": stage, "waits": None, "alone": True, "workers": None, "beside": [label(peer) for peer in running]}
    if stage == "exclusive":
        return slot, None
    # New stages have not reached their peak yet. Keep the whole group within what was free
    # before its first stage, and check the current load as well.
    cpu, mib = cost
    budget = [min(c["budget"][i] for c in running.values()) for i in (0, 1)] if running else [cores, memory]
    if (cpu > min(cores, budget[0] - sum(c["cpu"] for c in running.values())) or
            mib > min(memory, budget[1] - sum(c["mib"] for c in running.values()))):
        # If nothing else is running, start under the original rules and let nothing join this stage.
        return (None, "waiting for spare CPU or memory") if running else (slot, None)
    ceiling = min(MAX_WORKERS, int(os.environ.get("DORBIT_WORKERS", MAX_WORKERS)))
    workers = min(ceiling, max(cpu, budget[0] - sum(c["workers"] for c in running.values())))
    return dict(slot, alone=False, cpu=cpu, mib=mib, budget=budget, workers=workers), None


def admit(ticket, command):
    """Start a job's first stage in ticket order. It keeps its place and checkout until it exits."""
    with deciding():
        peers = {}
        for other in tickets():
            if other != ticket:
                claim = read_claim(other)
                if claim:
                    peers[other] = claim
                elif other.name < ticket.name:
                    return None, f"behind {label(other)}"
        for peer, claim in peers.items():
            if claim["uses"] == "exclusive":
                return None, f"behind {label(peer)}"
        stages, checkout, reason = classify(command)
        for peer, claim in peers.items():
            if stages == ["exclusive"] or len(peers) >= MAX_JOBS or claim["checkout"] == checkout:
                return None, f"behind {label(peer)}"
        slot, why = allot(stages[0], ticket, peers, COST[stages[0]])
        if not slot:
            return None, why
        # Clients of the previous launcher only read the role.
        claim = {"role": "exclusive", "stages": stages, "checkout": checkout, "reason": reason, **slot}
        publish(ticket, claim)
        # An earlier ticket may have appeared or started since we looked. Only the later one backs off.
        for other in tickets():
            if other.name < ticket.name and other not in peers:
                discard(ticket.with_suffix(".run"))
                return None, f"behind {label(other)}"
        return claim, None


def advance(ticket, claim, stage):
    """Give up the finished stage and claim the next one. Unadmitted tickets never hold this back."""
    with deciding():
        peers = {other: read_claim(other) for other in tickets() if other != ticket}
        cost = COST["import" if stage == "render" and "prepare" in claim["stages"] else stage]
        slot, why = allot(stage, ticket, {peer: found for peer, found in peers.items() if found}, cost)
        claim = dict(claim, **(slot or {"uses": None, "waits": stage, "alone": False}))
        publish(ticket, claim)
    return (claim if slot else None), why


def wait_turn(name, attempt, wanted=lambda: True):
    """Poll until attempt returns a claim. None means the wait took too long or is no longer wanted."""
    begin, said = time.time(), None
    while wanted():
        try:
            claim, why = attempt()
        except (PermissionError, TimeoutError) as error:
            claim, why = None, f"waiting for the queue, {error}"
        if claim:
            return claim
        if why != said:
            print(f"[lane] {name}: {why}", flush=True)
            said = why
        if time.time() - begin > LIMIT_SECONDS:
            print(f"[lane] {name}: gave up", flush=True)
            return None
        time.sleep(POLL_SECONDS)
    return None


def describe(claim):
    if claim["uses"] == "exclusive":
        return f"alone, {claim['reason']}"
    if claim["alone"]:
        return f"{claim['uses']} alone, too little spare capacity to share"
    detail = f"{claim['uses']} with {claim['workers']} workers"
    return detail + (" beside " + ", ".join(claim["beside"]) if claim["beside"] else "")


def job_name(ticket):
    return f"Local\\DorbitLane-{ticket.stem}"


def set_limits(job, flags):
    limits = JobLimits(flags=flags)
    if not KERNEL.SetInformationJobObject(wt.HANDLE(job), 9, ctypes.byref(limits), ctypes.sizeof(limits)):
        raise ctypes.WinError(ctypes.get_last_error())


def listen(listener, requests):
    """Pass stage requests to the main thread. Should this ever fail, the job's next request fails too."""
    with listener:
        while True:
            connection = listener.accept()
            try:
                requests.put((connection, connection.recv_bytes(100).decode()))
            except (OSError, EOFError, UnicodeDecodeError):
                connection.close()


def supervise(name, process, ticket, claim, requests):
    """Grant later stages in their reviewed order until the job exits."""
    while True:
        try:
            connection, stage = requests.get(timeout=.2)
        except queue.Empty:
            if process.poll() is not None:
                return process.returncode
            continue
        reply = {}
        if stage in claim["stages"][claim["stages"].index(claim["uses"]) + 1:]:
            begin = time.time()
            granted = wait_turn(name, lambda: advance(ticket, claim, stage), lambda: process.poll() is None)
            if granted:
                claim = granted
                print(f"[lane] {name}: next stage after {time.time() - begin:.0f} s ({describe(claim)})", flush=True)
            else:
                reply = {"error": f"The shared queue did not start the {stage} stage."}
        elif stage != claim["uses"]:
            reply = {"error": f"The {stage} stage is out of order."}
        try:
            with connection:
                connection.send_bytes(json.dumps(reply or {"workers": worker_share(claim)}).encode())
        except OSError:
            pass  # The job has ended. Collect its exit code.


def worker_share(claim):
    return str(claim["workers"]) if claim["workers"] else os.environ.get("DORBIT_WORKERS")


def run(name, command, ticket, claim):
    """Run in a job object, which identifies the job's processes and stops them if we are killed."""
    shared = claim["uses"] != "exclusive"
    env = dict(os.environ) if shared else None
    if claim["workers"]:
        env["DORBIT_WORKERS"] = worker_share(claim)
    requests = queue.SimpleQueue()
    if len(claim["stages"]) > 1:
        env["DORBIT_STAGES"] = rf"\\.\pipe\DorbitLane-{uuid.uuid4().hex}"
        listener = Listener(env["DORBIT_STAGES"], "AF_PIPE")
        threading.Thread(target=listen, args=(listener, requests), daemon=True).start()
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
        code = supervise(name, process, ticket, claim, requests) if len(claim["stages"]) > 1 else process.wait()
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
        stages, checkout, reason = classify(command)
        print(json.dumps({"stages": stages, "checkout": checkout, "reason": reason}, indent=2))
        return 0
    if Path(__file__).resolve().with_name("trial_queue.py").exists():
        sys.exit("Install this launcher outside the checkout. A copy per worktree would split the queue.")
    QUEUE.mkdir(exist_ok=True)
    ticket = QUEUE / f"{time.time_ns()}-{os.getpid()}.ticket"
    ticket.write_text(name)
    begin = time.time()
    try:
        claim = wait_turn(name, lambda: admit(ticket, command))
        if not claim:
            return 75
        print(f"[lane] {name}: start after {time.time() - begin:.0f} s ({describe(claim)})", flush=True)
        started = time.time()
        code = run(name, command, ticket, claim)
        print(f"[lane] {name}: exit {code} after {time.time() - started:.0f} s", flush=True)
        return code
    finally:
        discard(ticket.with_suffix(".tmp"))
        discard(ticket.with_suffix(".run"))
        discard(ticket)


if __name__ == "__main__":
    sys.exit(main())
