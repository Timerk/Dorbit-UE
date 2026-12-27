"""Check staged files and growth since main, without fetching LFS payloads."""

import argparse
from collections import defaultdict
from pathlib import PurePosixPath
import re
import subprocess
import sys

MB = 1_000_000
GIT_FILE = 1 * MB
DOC_IMAGE = MB // 2
LFS_FILE = 50 * MB
LIMITS = {
    "Documentation images": 5 * MB,
    "New Git data": 5 * MB,
    "New LFS data": 100 * MB,
    "Git history": 100 * MB,
    "LFS history": 2_000 * MB,
}

PACKAGES = {".uasset", ".umap", ".ubulk", ".upayload"}
IMAGES = {".jpg", ".jpeg", ".png", ".webp"}
EXCLUDED_DIRS = set("""
    art sourceart rawcontent references renders captures exports
    binaries deriveddatacache intermediate saved stagedbuilds packaged localbuilds
    .vs .idea .vscode __pycache__
""".split())
LOCAL_CONTENT = {"trial", "developers", "startercontent", "megascans", "mspresets", "collections"}
EXCLUDED_TYPES = set("""
    fbx glb gltf obj abc dae max ma mb ztl zpr spp psd psb kra xcf tif tiff
    tga bmp dds hdr exr svg gif wav flac mp3 ogg mp4 mov webm avi zip rar
    7z tar gz pak ucas utoc uexp pdb dll exe log sln slnx user pyc
""".split())
LFS_HEADER = b"version https://git-lfs.github.com/spec/v1"
POINTER = re.compile(re.escape(LFS_HEADER) + rb"\noid sha256:([a-f0-9]{64})\nsize ([1-9][0-9]*)\n")


def git(*args, data=None):
    return subprocess.check_output(["git", *args], input=data)


def staged_files():
    paths = defaultdict(list)
    for entry in git("ls-files", "--stage", "-z").split(b"\0")[:-1]:
        meta, name = entry.split(b"\t", 1)
        mode, oid, stage = meta.split()
        if stage != b"0" or mode == b"160000":
            raise SystemExit(f"Resolve conflicts and keep submodules out of the index: {name!r}")
        paths[oid].append(name.decode("utf-8"))
    return paths


def history(*revisions):
    # Include superseded files, even when a later commit deleted the path.
    return set(git("rev-list", "--objects", "--no-object-names", "--filter=object:type=blob",
                   "--filter-provided-objects", *revisions).splitlines())


def sizes_for(ids):
    sizes = git("cat-file", "--batch-check=%(objectsize)", data=b"".join(i + b"\n" for i in ids))
    return dict(zip(ids, map(int, sizes.splitlines()), strict=True))


def read_blob(process, oid):
    process.stdin.write(oid + b"\n")
    process.stdin.flush()
    _, kind, size = process.stdout.readline().split()
    if kind != b"blob":
        raise ValueError(f"Unexpected Git object {oid!r}")
    data = process.stdout.read(int(size))
    if process.stdout.read(1) != b"\n":
        raise ValueError(f"Incomplete Git object {oid!r}")
    return data


def file_error(name, data, pointer):
    path = PurePosixPath(name.lower())
    dirs = path.parts[:-1]
    ext = path.suffix
    if EXCLUDED_DIRS.intersection(dirs) or any(
        (a == "content" and b in LOCAL_CONTENT) or (a == "build" and b == "ue59") for a, b in zip(dirs, dirs[1:])
    ):
        return "keep generated files, samples and working art outside Git"
    if (ext[1:] in EXCLUDED_TYPES or ext.startswith((".blend", ".usd", ".sbs", ".vcxproj"))
            or path.name.endswith(".vc.db")):
        return "remove raw art, archives or generated output"
    if ext in PACKAGES:
        if "content" not in dirs:
            return "place Unreal packages under project or plugin Content/"
        if not pointer:
            return "expected a Git LFS pointer, install Git LFS and re-stage with git add --renormalize"
        return None
    if data.startswith(LFS_HEADER):
        return "only Unreal packages can use LFS"
    if ext in IMAGES:
        if not dirs or dirs[0] != "docs" or len(data) > DOC_IMAGE:
            return f"only docs/ images up to {DOC_IMAGE:,} bytes are permitted"
        return None
    try:
        if b"\0" not in data:
            data.decode("utf-8")
            return None
    except UnicodeDecodeError:
        pass
    return "expected UTF-8 text, move unrecognized binaries outside Git"


def check(base):
    paths = staged_files()
    previous = history(base)
    added = (history("HEAD", "^" + base) | paths.keys()) - previous
    sizes = sizes_for(sorted(previous | added))
    totals = {
        "Git history": sum(sizes.values()),
        "New Git data": sum(sizes[i] for i in added),
        "Documentation images": 0,
    }
    lfs_sizes = {}
    old_lfs = set()
    errors = []
    # Only small pointer candidates need reading from older commits. Read
    # staged blobs from Git, even when the working tree has smudged assets.
    with subprocess.Popen(["git", "cat-file", "--batch"], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as process:
        for oid, size in sizes.items():
            names = paths.get(oid, [])
            label = names[0] if names else oid[:12].decode()
            if size > GIT_FILE:
                if names or oid in added:
                    errors.append(f"{label}: Git blob exceeds {GIT_FILE:,} bytes ({size:,})")
                continue
            if not names and not 126 <= size <= 1024:
                continue
            data = read_blob(process, oid)
            pointer = POINTER.fullmatch(data)
            if pointer:
                key, raw_size = pointer.groups()
                payload = int(raw_size)
                if lfs_sizes.setdefault(key, payload) != payload:
                    errors.append(f"{label}: inconsistent sizes for the same LFS object")
                if oid in previous:
                    old_lfs.add(key)
                if payload > LFS_FILE and (names or oid in added):
                    errors.append(f"{label}: LFS file exceeds {LFS_FILE:,} bytes ({payload:,})")
            for name in names:
                if PurePosixPath(name.lower()).suffix in IMAGES:
                    totals["Documentation images"] += size
                error = file_error(name, data, pointer)
                if error:
                    errors.append(f"{name}: {error}")
    totals["New LFS data"] = sum(size for key, size in lfs_sizes.items() if key not in old_lfs)
    totals["LFS history"] = sum(lfs_sizes.values())
    for category, limit in LIMITS.items():
        total = totals[category]
        print(f"{category}: {total:,} / {limit:,} bytes")
        if total > limit:
            errors.append(f"{category} over budget ({total:,} > {limit:,} bytes)")
    return errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", default="origin/main", help="base revision for growth budgets")
    args = parser.parse_args()
    if git("rev-parse", "--is-shallow-repository").strip() == b"true":
        sys.exit("Full history required. Run git fetch --unshallow first.")
    errors = check(args.base)
    for error in errors:
        print(f"Rejected: {error!r}", file=sys.stderr)
    return int(bool(errors))


if __name__ == "__main__":
    sys.exit(main())
