"""Stage just the versioned story dialogue from the pinned scene source."""
import hashlib
import io
import os
from pathlib import Path
import re
import subprocess
import tarfile
import tempfile


REVISION = "1496c2231f27255b2346acabbf2507b4fe5345a4"
SOURCE = "https://github.com/Timerk/Dorbit.git"
BANK = Path(__file__).resolve().parent / "Content/Trial/Data/Radio"
DIGEST = "01fccbf9fe687d3e97f35458069819b757cafcb3691c43bf93f8a8017bcf521c"
VOICE = re.compile(r"assets/audio/radio/([a-z0-9_]+)_[0-9a-f]{10}\.ogg")


def digest(clips):
    result = hashlib.sha256()
    for name, data in sorted(clips.items()):
        result.update(name.encode("ascii") + b"\0" + hashlib.sha256(data).digest())
    return result.hexdigest()


def ready(folder=BANK):
    if not folder.is_dir() or folder.is_symlink():
        return False
    files = list(folder.iterdir())
    return (len(files) == 201 and all(p.is_file() and not p.is_symlink() and p.name.isascii() for p in files)
            and digest({p.name: p.read_bytes() for p in files}) == DIGEST)


def read_bank(repo):
    def git(*args):
        return subprocess.check_output(["git", *args], cwd=repo, timeout=600)

    names = git("ls-tree", "-r", "--name-only", REVISION, "assets/audio/radio").decode().splitlines()
    selected = [name for name in names if VOICE.fullmatch(name)]
    if len(selected) != 201:
        raise ValueError("Unexpected number of versioned dialogue files")
    data = git("archive", "--format=tar", REVISION, "--", *selected)
    clips = {}
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:") as archive:
        for entry in archive:
            match = VOICE.fullmatch(entry.name)
            if entry.isfile() and match:
                clips[match[1] + ".ogg"] = archive.extractfile(entry).read()
    if digest(clips) != DIGEST:
        raise ValueError("Dialogue filenames or contents differ from the pinned bank")
    return clips


def prepare(folder=BANK):
    if ready(folder):
        return
    local = os.environ.get("DORBIT_SOURCE")
    with tempfile.TemporaryDirectory(prefix="DorbitVoice-") as work:
        if not local:
            subprocess.run(["git", "init", "--quiet"], cwd=work, check=True, timeout=30)
            subprocess.run(["git", "remote", "add", "origin", SOURCE], cwd=work, check=True, timeout=30)
            subprocess.run(["git", "fetch", "--no-tags", "--depth=1", "--filter=blob:none",
                            "origin", REVISION], cwd=work, check=True, timeout=600)
        clips = read_bank(local or work)

    folder.mkdir(parents=True, exist_ok=True)
    if folder.is_symlink() or any(p.name not in clips or p.is_symlink() or not p.is_file()
                                  for p in folder.iterdir()):
        raise ValueError(f"Unexpected files in generated dialogue folder {folder}")
    for name, audio in clips.items():
        (folder / name).write_bytes(audio)
    if not ready(folder):
        raise ValueError("Incomplete dialogue bank")
    print("Staged 201 verified voice clips in", folder)


if __name__ == "__main__":
    prepare()
