"""Stage versioned story dialogue and cockpit type from the pinned scene source."""
import hashlib
import io
import os
from pathlib import Path
import re
import subprocess
import tarfile
import tempfile


REVISION = "8f50b76e769fb73768279f92212e12c9fbff12d0"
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


def from_source(reader):
    local = os.environ.get("DORBIT_SOURCE")
    with tempfile.TemporaryDirectory(prefix="DorbitVoice-") as work:
        if not local:
            subprocess.run(["git", "init", "--quiet"], cwd=work, check=True, timeout=30)
            subprocess.run(["git", "remote", "add", "origin", SOURCE], cwd=work, check=True, timeout=30)
            subprocess.run(["git", "fetch", "--no-tags", "--depth=1", "--filter=blob:none",
                            "origin", REVISION], cwd=work, check=True, timeout=600)
        return reader(local or work)


FONTS = BANK.parent / "Fonts"
FACES = ("Rajdhani-SemiBold.ttf", "Rajdhani-Bold.ttf", "OFL.txt")
FONT_DIGEST = "c4821f262f0f193d94933825b3ee706965e85182786c96d3e4b62920a3a5bc0a"


def fonts_ready(folder=FONTS):
    return (not folder.is_symlink() and
            all((folder / name).is_file() and not (folder / name).is_symlink() for name in FACES) and
            digest({name: (folder / name).read_bytes() for name in FACES}) == FONT_DIGEST)


def prepare_fonts(folder=FONTS):
    if fonts_ready(folder):
        return
    faces = from_source(lambda repo: {
        name: subprocess.check_output(["git", "show", f"{REVISION}:assets/ui/fonts/{name}"], cwd=repo, timeout=120)
        for name in FACES})
    if digest(faces) != FONT_DIGEST:
        raise ValueError("Cockpit typefaces or OFL differ from the pinned source")
    folder.mkdir(parents=True, exist_ok=True)
    if folder.is_symlink() or any(p.is_symlink() or not p.is_file() or p.name not in faces for p in folder.iterdir()):
        raise ValueError(f"Unexpected files in generated font folder {folder}")
    for name, data in faces.items():
        (folder / name).write_bytes(data)


CONSOLE = BANK.parent / "Console"
ICONS = ("overview hangar hull damage cargo skylab research hunter quests shield gates "
         "settings connection quit wallet speed").split()
ART = ["equipment-atlas.png", "menu/hangar-background.png", *(f"menu/{icon}.svg" for icon in ICONS)]
for directory, names in {
    "portraits": "brell sato vale vance",
    "ammo": "x1 x2 x3 x4",
    "rockets": "eco-10 hst-1 hst-2 hstrm-01 plt-2021 plt-2026 plt-3030 r-310",
    "extras": "ammo-cpu cargo-expander generator-cpu rep-1 rep-2 repair-auto slot-cpu-1",
    "resources": "duranium endurium promerium prometid prometium seprom terbium xenomit",
    "skylab": "station robot-advanced robot-standard",
    "research": ("bounty_claims cargo_compression composite_armor field_repairs guidance_systems "
                 "reinforced_plating salvage_drones shield_capacitors shield_harmonics warhead_tuning xeno_targeting"),
}.items():
    ART.extend(f"{directory}/{name}.png" for name in names.split())
ART_DIGEST = "b5561b140bae11497a4d6c37a3a12b734c4d3836212af3b0f39ac4f45c9369bf"


def console_ready(folder=CONSOLE):
    return (folder.is_dir() and not folder.is_symlink() and
            all(p.is_file() and not p.is_symlink() for p in folder.iterdir()) and
            digest({p.name: p.read_bytes() for p in folder.iterdir()}) == ART_DIGEST)


def prepare_console(folder=CONSOLE):
    if console_ready(folder):
        return
    assets = from_source(lambda repo: {
        Path(name).name: subprocess.check_output(["git", "show", f"{REVISION}:assets/ui/{name}"],
                                                 cwd=repo, timeout=120)
        for name in ART})
    if digest(assets) != ART_DIGEST:
        raise ValueError("Station console art differs from the pinned source")
    folder.mkdir(parents=True, exist_ok=True)
    if folder.is_symlink() or any(p.is_symlink() or not p.is_file() or p.name not in assets for p in folder.iterdir()):
        raise ValueError(f"Unexpected files in generated console folder {folder}")
    for name, data in assets.items():
        (folder / name).write_bytes(data)


def prepare(folder=BANK):
    if ready(folder):
        return
    clips = from_source(read_bank)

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
