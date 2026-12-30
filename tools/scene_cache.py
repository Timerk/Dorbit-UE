"""Seed or restore an independent, verified copy of the pinned Map One export."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile

if __package__:
    from tools import export_scene
else:
    import export_scene


# SHA-256 of the sorted {relative path: file SHA-256} JSON, excluding .exported.
# Only share this tested export. A new exporter can still run locally as usual.
EXPORT_KEY = "58a099e0e3ac5ccf1e7f41f89e84c75f3d93082477fb901ce160fb18f818dc22"
SCENE_HASH = "266a9996790c1f2ccc5326f683427b3e23e59712f3d3024734140b6d5dcaf6e9"


def cache_root():
    local = Path(os.environ.get("LOCALAPPDATA") or Path.home() / ".cache")
    return local / "Dorbit" / "Scenes"


def is_folder(path):
    info = path.lstat()
    if stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
        raise ValueError(f"Refusing linked scene entry {path}")
    if not (stat.S_ISDIR(info.st_mode) or stat.S_ISREG(info.st_mode)):
        raise ValueError(f"Unexpected scene entry {path}")
    return stat.S_ISDIR(info.st_mode)


def copy_verified(source, target):
    """Build the inventory from copied bytes. Never use paths supplied by a marker."""
    hashes, sizes = {}, {}

    def copy_folder(folder):
        for path in folder.iterdir():
            if is_folder(path):
                copy_folder(path)
                continue
            relative = path.relative_to(source).as_posix()
            if relative == ".exported":
                continue
            digest = hashlib.sha256()
            (target / relative).parent.mkdir(parents=True, exist_ok=True)
            with path.open("rb") as reader, (target / relative).open("xb") as writer:
                for block in iter(lambda: reader.read(1024 * 1024), b""):
                    digest.update(block)
                    writer.write(block)
                sizes[relative] = writer.tell()
            hashes[relative] = digest.hexdigest()

    if not is_folder(source) or is_folder(source / ".exported"):
        raise ValueError("Missing export marker")
    marker = (source / ".exported").read_text(encoding="utf-8")
    manifest = json.loads(marker)
    if not isinstance(manifest, dict) or manifest.get("key") != EXPORT_KEY:
        raise ValueError("Outdated export marker")
    copy_folder(source)
    if hashlib.sha256(json.dumps(hashes, sort_keys=True).encode()).hexdigest() != SCENE_HASH:
        raise ValueError("Scene does not match the reviewed Map One export")
    if manifest != {"key": EXPORT_KEY, "files": sizes}:
        raise ValueError("Incomplete export marker")
    (target / ".exported").write_text(json.dumps({"key": EXPORT_KEY, "files": sizes}), encoding="utf-8")


def transfer(*, seed=False):
    local = export_scene.SCENE
    shared = cache_root() / EXPORT_KEY
    source, destination = (local, shared) if seed else (shared, local)
    if os.path.lexists(destination):
        print("Leaving existing scene untouched at", destination)
        return False
    if export_scene.cache_key() != EXPORT_KEY:
        raise ValueError("No shared scene for this exporter")
    if not source.is_dir():
        raise ValueError(f"No scene at {source}")
    if destination.resolve().is_relative_to(source.resolve()):
        raise ValueError("Scene copy would contain itself")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent, prefix=".copy-") as work:
        staged = Path(work) / "scene"
        copy_verified(source, staged)
        if export_scene.cache_key() != EXPORT_KEY:
            raise ValueError("Exporter changed during copy")
        # A concurrent publisher can win. Never merge trees or replace its files.
        if os.path.lexists(destination):
            return False
        try:
            staged.rename(destination)
        except OSError:
            if os.path.lexists(destination):
                return False
            raise
    print("Verified Map One scene copied to", destination, flush=True)
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("task", choices=("seed", "restore", "prepare"))
    parser.add_argument("--full", action="store_true")
    args = parser.parse_args()
    if args.full and args.task != "prepare":
        parser.error("--full requires prepare")
    try:
        transfer(seed=args.task == "seed")
    except (OSError, ValueError) as error:
        if args.task != "prepare":
            sys.exit(str(error))
        print("Shared scene unavailable.", error, flush=True)
    if args.task == "prepare":
        # Preserve normal local validation, export fallback and editor bounds.
        command = [sys.executable, export_scene.ROOT / "Unreal/trial.py", "prepare"]
        if args.full:
            command.append("--full")
        sys.exit(subprocess.run(command, cwd=export_scene.ROOT).returncode)


if __name__ == "__main__":
    main()
