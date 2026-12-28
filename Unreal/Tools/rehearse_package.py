"""Verify Windows package swaps in a new private directory. Never launches the game."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import tempfile
import time


ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build/ue59/standalone/Windows"
REQUIRED = ("Dorbit.exe", "Dorbit/Binaries/Win64/Dorbit.exe",
            "Dorbit/Content/Paks/Dorbit-Windows.pak", "Dorbit/Content/Paks/Dorbit-Windows.ucas",
            "Dorbit/Content/Paks/Dorbit-Windows.utoc")


def inventory(root):
    files = {}

    def visit(path):
        if path.is_symlink() or path.resolve(strict=True) != path:
            raise ValueError(f"Unexpected link in package {path}")
        if path.name.lower() == "saved":
            raise ValueError("Use a fresh build without Saved directories")
        if path.is_dir():
            for entry in sorted(path.iterdir()):
                visit(entry)
        elif path.is_file():
            digest = hashlib.sha256()
            with path.open("rb") as stream:
                for block in iter(lambda: stream.read(1024 * 1024), b""):
                    digest.update(block)
            files[path.relative_to(root).as_posix()] = digest.hexdigest()
        else:
            raise ValueError(f"Unexpected package entry {path}")

    visit(root)
    if any(name not in files or not (root / name).stat().st_size for name in REQUIRED):
        raise ValueError("Incomplete package")
    return files


def verify(root, expected):
    if inventory(root) != expected:
        raise ValueError(f"File list or bytes changed in {root}")


def move_directory(source, destination):
    # A Windows scanner can briefly hold files after hashing a new install.
    # Retry only while the original is intact and the target remains absent.
    for attempt in range(21):
        try:
            source.rename(destination)
            return
        except PermissionError:
            if attempt == 20 or not source.is_dir() or destination.exists():
                raise
            time.sleep(.25)


def rehearse(parent, previous=None):
    parent = parent.resolve(strict=True)
    if parent.is_relative_to(ROOT):
        raise ValueError("Use a private working directory outside the checkout")
    current = inventory(BUILD)
    if previous:
        previous = previous.resolve(strict=True)
        if parent.is_relative_to(previous / "Windows"):
            raise ValueError("Keep the backup separate")
        before = json.loads((previous / "before.json").read_text(encoding="utf-8"))
        verify(previous / "Windows", before)
        if before == current:
            raise ValueError("The update must differ from the baseline")

    work = Path(tempfile.mkdtemp(prefix="DorbitRelease-", dir=parent))
    print("Private staging directory", work)
    installed = work / "Windows"
    if not previous:
        shutil.copytree(BUILD, installed)
        verify(installed, current)
        verify(BUILD, current)
        (work / "before.json").write_text(json.dumps(current, indent=2), encoding="utf-8")
        print("Verified baseline files", len(current))
        return work

    old, new = work / "Previous", work / "Update"
    shutil.copytree(previous / "Windows", installed)
    verify(installed, before)
    shutil.copytree(BUILD, new)
    verify(new, current)
    verify(BUILD, current)
    (work / "after.json").write_text(json.dumps(current, indent=2), encoding="utf-8")
    for incoming, outgoing, expected in ((new, old, current), (old, new, before), (new, old, current)):
        move_directory(installed, outgoing)
        try:
            move_directory(incoming, installed)
        except OSError:
            if not installed.exists():
                move_directory(outgoing, installed)
            raise
        verify(installed, expected)
        print("Verified", incoming.name, len(expected), "files")
    verify(previous / "Windows", before)
    return work


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("parent", type=Path, help="Existing private scratch directory outside Git")
    parser.add_argument("--previous", type=Path, help="Baseline folder printed by an earlier run")
    args = parser.parse_args()
    try:
        rehearse(args.parent, args.previous)
    except (OSError, ValueError) as error:
        parser.exit(1, f"Package rehearsal stopped. {error}\n")
