"""Small, engine-independent checks and per-process workstation budgets."""
import ctypes
import json
from multiprocessing.connection import Client
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
RULES = ("first_flight", "service_controls", "station_comparison", "generators", "station_rules")


def compiler_environment():
    env = os.environ.copy()
    if os.name != "nt" or shutil.which("cl"):
        return env
    # Import the VS environment for this child only. Keep user paths out of shell commands.
    vs = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
    setup = subprocess.check_output(
        [vs, "-latest", "-products", "*", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
         "-find", "VC/Auxiliary/Build/vcvars64.bat", "-utf8"], encoding="utf-8", timeout=30).strip()
    if not setup or not Path(setup).is_file():
        sys.exit("Install Visual Studio C++ Build Tools or use a developer prompt")
    settings = subprocess.check_output(
        ['cmd.exe', '/d', '/u', '/c', 'call', setup, '>', 'nul', '&&', 'set'],
        env=dict(env, PATH=str(vs.parent) + os.pathsep + env["PATH"]), encoding="utf-16-le", timeout=60)
    for line in settings.splitlines():
        key, sep, value = line.partition("=")
        if key and sep:
            env[key.upper()] = value
    return env


def logic():
    env = compiler_environment()
    compiler = shutil.which("cl.exe" if os.name == "nt" else "c++", path=env["PATH"])
    if not compiler:
        sys.exit("Install a C++17 compiler for the logic checks")
    with tempfile.TemporaryDirectory(prefix="DorbitLogic-") as work:
        for name in RULES:
            source = ROOT / "tests" / (name + ".cpp")
            exe = Path(work) / (name + (".exe" if os.name == "nt" else ""))
            if os.name == "nt":
                command = [compiler, "/nologo", "/std:c++17", "/EHsc", "/utf-8", "/UNDEBUG",
                           str(source), "/Fe:" + str(exe), "/link", "/STACK:8388608"]
            else:
                command = [compiler, "-std=c++17", "-UNDEBUG", source, "-o", exe]
            subprocess.run(command, env=env, cwd=work, check=True, timeout=120)
            subprocess.run([exe], cwd=work, check=True, timeout=60)
            print("Passed", name, flush=True)


def available_mib():
    if os.name == "nt":
        class Status(ctypes.Structure):
            _fields_ = [("size", ctypes.c_uint32), ("load", ctypes.c_uint32),
                        ("total", ctypes.c_uint64), ("free", ctypes.c_uint64), ("rest", ctypes.c_uint64 * 5)]
        status = Status(size=ctypes.sizeof(Status))
        if not ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status)):
            raise OSError("Cannot measure free memory")
        return status.free // (1024 * 1024)
    for line in Path("/proc/meminfo").read_text().splitlines():
        if line.startswith("MemAvailable:"):
            return int(line.split()[1]) // 1024
    raise OSError("Cannot measure free memory")


def stage(name):
    """Before a build or editor launch, wait for its turn in tools/lane.py. Direct runs continue at once."""
    address = os.environ.get("DORBIT_STAGES")
    if not address:
        return
    with Client(address, "AF_PIPE") as launcher:
        launcher.send_bytes(name.encode())
        reply = json.loads(launcher.recv_bytes())
    if "error" in reply:
        sys.exit(reply["error"])
    # Each stage gets a fresh share. None restores the submitter's own setting.
    os.environ.pop("DORBIT_WORKERS", None)
    if reply["workers"]:
        os.environ["DORBIT_WORKERS"] = reply["workers"]


def worker_limit():
    # The scheduler assigns a CPU share. Recheck RAM when each heavy phase actually starts.
    if "DORBIT_WORKERS" not in os.environ:
        return None
    share = int(os.environ["DORBIT_WORKERS"])
    if share < 1:
        sys.exit("DORBIT_WORKERS must be positive")
    return max(1, min(share, (os.cpu_count() or 1) - 2, (available_mib() - 6000) // 1536))


def shader_options():
    limit = worker_limit()
    if not limit:
        return []
    unused = max(0, (os.cpu_count() or 1) - limit)
    return ["-ini:Engine:[DevOptions.Shaders]:ShaderCompilerCoreCountThreshold=1024,"
            f"[DevOptions.Shaders]:NumUnusedShaderCompilingThreads={unused},"
            f"[DevOptions.Shaders]:NumUnusedShaderCompilingThreadsDuringGame={unused}"]
