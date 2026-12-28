"""Recreate Map One from the original inputs without importing Dorbit history."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SCENE = ROOT / "build/ue59/scene"
# Includes the two assault roles and their per-type finishes.
REVISION = "8f50b76e769fb73768279f92212e12c9fbff12d0"
SOURCE = "https://github.com/Timerk/Dorbit.git"
INPUTS = [
    "tools/import_ship_materials.gd*", "tools/import_alien_materials.gd*",
    "tools/import_sylith_ships.gd*", "scripts", "shaders", "scenes",
    "assets/ships/catalog.json", "assets/ships/*.glb*", "assets/aliens/*.glb*",
    "assets/aliens/*-surface.png",
    "assets/sector/asteroid-belt-*.glb*", "assets/sector/lane", "assets/sector/tidal",
    "assets/sector/surfaces", "assets/sector/*.png*", "assets/sector/*.json",
    "assets/sector/transit-gate.glb*", "assets/sector/derelict.glb*",
    "assets/sector/outpost-supply-stage.glb*",
    "assets/ui/fonts", "assets/ui/menu/*.svg*", "assets/ui/menu/hangar-background.png*",
    "assets/ui/skylab/station.png*",
    "assets/ui/maps/plates/m*.webp", "assets/ui/ships/*.png", "assets/ui/ammo/*.png",
    "assets/ui/rockets/*.png",
]
SECTOR_FILES = [
    "outpost-01-collision.json", "gantry-roughness.png", "colony-surface-war.png",
    "nebula-panorama.png", "mineral-surface.png", "surfaces/weather.png",
    "surfaces/plates_masks.png", "surfaces/plates_normal.png",
]


def inputs(project):
    def git(*args):
        subprocess.run(["git", *args], cwd=project, check=True, timeout=600)

    local = os.environ.get("DORBIT_SOURCE")
    if local:
        # Use the pinned Git objects even if the user's working tree has edits.
        git("clone", "--shared", "--no-checkout", str(Path(local).resolve()), ".")
    else:
        git("init", "--quiet")
        git("remote", "add", "origin", SOURCE)
        git("fetch", "--no-tags", "--depth=1", "--filter=blob:none", "origin", REVISION)
    git("sparse-checkout", "set", "--no-cone", *("/" + path for path in INPUTS))
    git("checkout", "--detach", REVISION)


def headless(command, *args):
    # Godot may report a failed resource import while returning zero.
    result = subprocess.run([*command, *args], stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, timeout=1800)
    if result.returncode or b"ERROR:" in result.stdout:
        sys.stdout.buffer.write(result.stdout)
        sys.exit("Godot scene preparation failed.")


def cache_key():
    files = [Path(__file__), ROOT / "Unreal/Tools/export_scene.gd"]
    return hashlib.sha256(b"".join(path.read_bytes() for path in files)).hexdigest()


def inventory():
    return {path.relative_to(SCENE).as_posix(): path.stat().st_size
            for path in SCENE.rglob("*") if path.is_file() and path.name != ".exported"}


def main():
    marker = SCENE / ".exported"
    if "--reuse" in sys.argv and marker.is_file():
        try:
            manifest = json.loads(marker.read_text(encoding="utf-8"))
        except ValueError:
            manifest = None
        if manifest == {"key": cache_key(), "files": inventory()}:
            print("Reusing Map One in", SCENE)
            return
    default = (Path(os.environ.get("LOCALAPPDATA", "")) /
               "Programs/Godot/4.7.2-stable/Godot_v4.7.2-stable_win64_console.exe")
    godot = os.environ.get("GODOT") or (str(default) if default.is_file() else shutil.which("godot"))
    if not godot:
        sys.exit("Install Godot 4.7.2 or set GODOT to the executable for the one-time scene export.")
    version = subprocess.check_output([godot, "--version"], text=True).strip()
    if not version.startswith("4.7.2."):
        sys.exit(f"Expected Godot 4.7.2, got {version}")

    SCENE.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="DorbitExport-") as directory:
        project = Path(directory)
        inputs(project)
        # Isolate imports from the game profile, editor plugins and any other checkout.
        (project / "project.godot").write_text(
            'config_version=5\n[application]\nconfig/name="DorbitMapExport"\n'
            '[editor]\nimport/use_multiple_threads=false\n', encoding="utf-8")
        shutil.copyfile(ROOT / "Unreal/Tools/export_scene.gd", project / "export_scene.gd")
        command = [godot, "--headless", "--path", project]
        print("Importing Map One inputs in headless Godot...", flush=True)
        headless(command, "--import")
        headless(command, "--script", "res://export_scene.gd")
        scene = project / "build/ue59/scene"
        for name in SECTOR_FILES:
            dest = scene / "sector" / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(project / "assets/sector" / name, dest)
        subprocess.run([sys.executable, "-m", "unittest", "discover", "-s", "tests",
                        "-p", "test_unreal_export.py"], check=True, cwd=ROOT,
                       env={**os.environ, "DORBIT_EXPORT_PROJECT": str(project)})
        marker.unlink(missing_ok=True)
        shutil.copytree(scene, SCENE, dirs_exist_ok=True)
        marker.write_text(json.dumps({"key": cache_key(), "files": inventory()}), encoding="utf-8")
    print("Map One ready in", SCENE)


if __name__ == "__main__":
    main()
