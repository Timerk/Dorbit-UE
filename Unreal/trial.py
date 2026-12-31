"""Build, import, test or play the Map One flight trial."""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time

if __name__ == "__main__" and not __package__:
    import flight_wire
    import import_cache
    import quick_checks
    import radio_bank
else:
    from Unreal import flight_wire, import_cache, quick_checks, radio_bank

PROJECT = Path(__file__).resolve().parent
REPO = PROJECT.parent
GAME = PROJECT / "Dorbit.uproject"
SAVED = PROJECT / "Saved"
TRIAL = PROJECT / "Content/Trial"
READY = TRIAL / ".ready"
SCENE = REPO / "build/ue59/scene"
ARCHIVE = REPO / "build/ue59/standalone"
WINDOWS = ARCHIVE / "Windows"
GAME_EXE = Path("Dorbit/Binaries/Win64/Dorbit.exe")
FULL_HD = ("-ResX=1920", "-ResY=1080")
# Keep this profile local to the multiplayer launcher. The solo build retains its original settings.
PAIR_GRAPHICS = ("-ForceDPCVars=r.ScreenPercentage=70,r.Streaming.PoolSize=512,"
                 "sg.ShadowQuality=2,sg.GlobalIlluminationQuality=1,sg.ReflectionQuality=1,"
                 "r.Shadow.Virtual.MaxPhysicalPages=512")
PAIR_LIMIT = "-ini:GameUserSettings:[/Script/Engine.GameUserSettings]:FrameRateLimit="
CAPTURES = ("FlightMenu", "Approach", "Impact", "ShieldBreak", "HullHit", "Destruction", "Debris", "Boost", "Waymark",
            "Docks", "Channel", "Wreck", "Gate", "Aegis",
            "CloseShield", "CloseBreak", "CloseHull", "CloseBlast", "CloseSmoke")


def run(*args, timeout=1800):
    print(">", subprocess.list2cmdline(args), flush=True)
    subprocess.run(args, cwd=REPO, check=True, timeout=timeout)


def export(*args):
    run(sys.executable, REPO / "tools/export_scene.py", *args)


def engine_dir():
    base = Path(os.environ.get("UE_59_ROOT", Path(os.environ["ProgramFiles"]) / "Epic Games/UE_5.9"))
    version_file = base / "Engine/Build/Build.version"
    if not version_file.is_file():
        sys.exit(f"Install Unreal Engine 5.9 or set UE_59_ROOT to its directory. No {version_file}")
    version = json.loads(version_file.read_text(encoding="utf-8-sig"))
    if (version["MajorVersion"], version["MinorVersion"]) != (5, 9):
        sys.exit(f"Expected Unreal Engine 5.9 at {base}")
    return base / "Engine"


def editor_job(engine, name, *args, offline_audio=False, timeout=3600):
    SAVED.mkdir(exist_ok=True)
    log = SAVED / f"{name}-{time.time_ns()}.log"
    editor = engine / "Binaries/Win64/UnrealEditor-Cmd.exe"
    # The private desktop job closes its children even on a timeout.
    try:
        run(sys.executable, REPO / "tools/background.py", editor, GAME,
            "-unattended", "-nosplash", "-DeterministicAudio" if offline_audio else "-nosound", "-nop4", "-NoLiveCoding",
            "-NoLoadStartupPackages", "-NoAutoLoadPackages", "-NoCrashDialog",
            "-RenderOffscreen", f"-abslog={log}", *quick_checks.shader_options(), *args, timeout=timeout)
    except subprocess.CalledProcessError:
        if log.is_file() and "GetLastError=4551" in log.read_text(encoding="utf-8-sig", errors="replace"):
            sys.exit("Windows Application Control blocked a module. Check Code Integrity events for the file.")
        raise
    finally:
        print("Log", log)
    return checked_log(log)


def checked_log(log):
    content = log.read_text(encoding="utf-8-sig", errors="replace")
    if any(item in content for item in ("Fatal error:", "LogPython: Error:", "LogFlightTrial: Error:", "LogFlightLink: Error:",
                                        "LogFlightCatalog: Error:", "LogMapOne: Error:", "LogIssuedFlight: Error:", "LogMenuSession: Error:",
                                        "LogEnhancedInput: Error:", "LogShaderCompilers: Error:", "LogMaterial: Error:", "Failed to compile Material",
                                        "Default Material will be used", "Missing bUsedWith", "missing usage flag")):
        sys.exit(f"Errors in {log}")
    return content


def build(engine):
    limit = quick_checks.worker_limit()
    options = [f"-MaxParallelActions={limit}"] if limit else []
    run(engine / "Build/BatchFiles/Build.bat", "DorbitEditor", "Win64", "Development",
        f"-Project={GAME}", "-WaitMutex", "-NoHotReloadFromIDE", *options, timeout=3600)


def sign_modules(thumbprint):
    """Sign only the two local Development DLLs, using an existing Windows user certificate."""
    modules = [PROJECT / f"Binaries/Win64/UnrealEditor-{name}.dll" for name in ("Dorbit", "DorbitEditor")]
    if not all(module.is_file() for module in modules):
        sys.exit("Build both Development modules before signing.")
    sign_files(thumbprint, modules)


def sign_package(thumbprint):
    require_package()
    sign_files(thumbprint, [WINDOWS / GAME_EXE, WINDOWS / "Dorbit.exe"])


def sign_files(thumbprint, files):
    if not re.fullmatch(r"[a-fA-F0-9]{40}", thumbprint or ""):
        sys.exit("Specify the 40 hexadecimal digits of the code signing certificate thumbprint.")
    sdk = Path(os.environ["ProgramFiles(x86)"]) / "Windows Kits/10/bin"
    tools = [p for p in sdk.glob("*/x64/signtool.exe") if re.fullmatch(r"\d+(\.\d+){3}", p.parents[1].name)]
    if not tools:
        sys.exit("Install Windows SDK Signing Tools for Desktop Apps.")
    tool = max(tools, key=lambda p: tuple(map(int, p.parents[1].name.split("."))))
    # /sha1 selects the certificate in CurrentUser/My. The file digest uses SHA-256.
    run(tool, "sign", "/s", "My", "/sha1", thumbprint, "/fd", "SHA256", *files)
    for path in files:
        run(tool, "verify", "/pa", path)


def prepare(engine, full=False):
    export("--reuse")
    radio_bank.prepare()
    radio_bank.prepare_fonts()
    radio_bank.prepare_console()
    build(engine)
    import_assets(engine, full)


def import_assets(engine, full=False):
    # MaterialEditingLibrary.recompile_material in 5.9 requires a real RHI.
    cache = SAVED / "TrialImport.json"
    current = import_cache.inputs(PROJECT, SCENE, engine)
    changed = None if full else import_cache.changes(cache, current, TRIAL)
    if changed == []:
        require_assets()
        print("Trial import unchanged. Skipping Unreal import.")
        return
    selected = ",".join(changed or [])
    print("Updating trial materials: " + selected if selected else "Full trial import", flush=True)
    options = [f"-DorbitRecipes={selected}"] if selected else []
    cache.unlink(missing_ok=True)
    READY.unlink(missing_ok=True)
    script = PROJECT / "Tools/import_trial.py"
    log = editor_job(engine, "Import", "-run=pythonscript", f"-script={script}", "-AllowCommandletRendering", *options)
    receipt = "DORBIT_MATERIAL_IMPORT_OK " + selected if selected else "DORBIT_TRIAL_IMPORT_OK"
    if not any(line.endswith(receipt) for line in log.splitlines()):
        sys.exit("Import did not finish")
    if current != import_cache.inputs(PROJECT, SCENE, engine):
        sys.exit("Trial inputs changed during import. Run prepare again.")
    files = sorted(asset.name for asset in TRIAL.glob("*.uasset"))
    validate_assets(files)
    READY.write_text(json.dumps(files), encoding="utf-8")
    cache.write_text(json.dumps(dict(current, outputs=import_cache.outputs(TRIAL))), encoding="utf-8")


def require_assets():
    files = json.loads(READY.read_text(encoding="utf-8")) if READY.exists() else []
    validate_assets(files)


def validate_assets(files):
    # Earlier Map One imports have a valid file list but lack the effects
    # and opaque belt material referenced by the flight scene.
    required = {"M_ConsoleShip.uasset", "M_ConsoleReflection.uasset", "M_Vent.uasset", "M_Solid_BasaltWedge.uasset", "M_ShieldCell.uasset", "M_AlienDrive.uasset",
                "M_Strike.uasset", "M_Tracer.uasset", "M_BlastSpark.uasset", "M_Spall.uasset", "M_RocketWake.uasset",
                "ChartM1.uasset", "ChartM2.uasset", "ChartM3.uasset", "ChartM4.uasset", "ChartM5.uasset",
                "ChartVG.uasset", "ChartKG.uasset", "ChartSG.uasset", "HudWaymark.uasset", "HudPulse4.uasset", "HudRocket6.uasset",
                "HullFin.uasset", "HullWedge.uasset", "HullKeel.uasset", "M_Hangar.uasset", "LiftSector.uasset",
                "Pinhole.uasset", "Custodian.uasset", "Wisp.uasset"}
    if not radio_bank.ready() or not radio_bank.fonts_ready() or not radio_bank.console_ready() or not required.issubset(files) or not all(
            (TRIAL / name).is_file() for name in [*files, "Data/collision.json", "Data/map1.json"]):
        sys.exit("Run the prepare task first. The trial asset import is incomplete or out of date.")


PREVIEW_PAGES = ("Services", "Shipyard", "Generators", "Lasers", "Armory", "Foundry", "Research",
                 "Extras", "Shipping", "Cargo", "Boosts", "Journal", "RollCall", "Hunts", "Galaxy",
                 "Engineering", "Forecast", "Collectors", "Utilities")


def check_preview(engine, pages):
    build(engine)
    run_id = time.time_ns()
    folder = SAVED / f"Preview-{run_id}"
    folder.mkdir(parents=True)
    started = time.time()
    log = editor_job(engine, "Preview", "-game", "-DorbitMenu", f"-DorbitMenuPreview={run_id}",
                     "-DorbitPages=" + "+".join(pages), "-windowed", "-ResX=1280", "-ResY=720",
                     "-ForceRes", "-UseFixedTimeStep", "-FPS=60", PAIR_GRAPHICS, timeout=300)
    expected = {folder / f"{page}.png" for page in pages}
    if (f"DORBIT_PREVIEW_OK run={run_id} pages={len(pages)}" not in log or
            "LogMapOne: Display: Map One:" in log or set(folder.iterdir()) != expected):
        sys.exit(f"Incomplete or unexpected station preview in {folder}")
    seen = set()
    for path in sorted(expected):
        check_capture(path, started, 1280, 720)
        data = path.read_bytes()
        digest = hashlib.sha256(data).digest()
        if (not data.startswith(b"\x89PNG\r\n\x1a\n") or not data.endswith(b"IEND\xaeB\x60\x82")
                or digest in seen):
            sys.exit(f"Invalid or duplicate preview: {path}")
        seen.add(digest)


def check_headless(engine):
    require_assets()
    build(engine)
    report = SAVED / f"Tests-{time.time_ns()}"
    editor_job(engine, "Tests", "-nullrhi", "-ExecCmds=Automation RunTests Dorbit.; Quit",
               "-TestExit=Automation Test Queue Empty", f"-ReportExportPath={report}")
    results = json.loads((report / "index.json").read_text(encoding="utf-8-sig"))
    expected = {"Dorbit.Flight.Replay", "Dorbit.Flight.Waymark", "Dorbit.Flight.Sentinel", "Dorbit.Flight.MapOne",
                "Dorbit.Flight.Wingman", "Dorbit.Flight.Navigation", "Dorbit.Flight.Menu", "Dorbit.Flight.Console", "Dorbit.Flight.Gamepad", "Dorbit.Flight.LessonBindings",
                "Dorbit.Flight.HangarBay", "Dorbit.Flight.FleetArt", "Dorbit.Flight.Cockpit", "Dorbit.Flight.ContactOverlay",
                "Dorbit.Flight.ArenaScenery", "Dorbit.Flight.AssaultProjectors", "Dorbit.Flight.Breakup",
                "Dorbit.Flight.Exhaust", "Dorbit.Flight.EquipmentFX", "Dorbit.Flight.Radio",
                "Dorbit.Flight.GraphicsReset", "Dorbit.Trial.MeshDecode"}
    passed = {test["fullTestPath"] for test in results["tests"] if test["state"] == "Success"}
    if results["failed"] or expected - passed:
        sys.exit(f"Missing or failed tests: {expected - passed}. See {report}")


def check(engine):
    check_headless(engine)
    started = time.time()
    log = editor_job(engine, "Flight", "-game", "-DorbitSmoke", "-windowed", *FULL_HD,
                     "-UseFixedTimeStep", "-FPS=60")
    check_flight(log, SAVED, started)


def check_motion(engine, salvo=False, side=False, blast=False):
    require_assets()
    build(engine)
    run_id = time.time_ns()
    folder, option, count, receipt = ("Salvo", "SalvoMotion", 120, "DORBIT_SALVO_OK frames=120") if salvo else (
        "Motion", "Motion", 300, "DORBIT_TRIAL_SMOKE_OK")
    if blast:
        folder, option, count, receipt = "Blast", "BlastMotion", 390, "DORBIT_BLAST_OK frames=390 hud=1"
    frames = SAVED / f"{folder}-{run_id}"
    frames.mkdir(parents=True)
    started = time.time()
    extra = ("-DorbitSalvoSide",) if side else ()
    log = editor_job(engine, option, "-game", "-DorbitSmoke", f"-Dorbit{option}={run_id}", *extra,
                     "-windowed", *FULL_HD, "-UseFixedTimeStep", "-FPS=60")
    if receipt not in log:
        sys.exit("Motion flight did not complete")
    if blast:
        check_catalog_images(frames, [f"Frame-{i:03d}.png" for i in range(count)], started)
        print(count, "staged 1080p combat frames at 30 Hz in", frames)
        return
    for frame in range(count):
        check_capture(frames / f"Frame-{frame:03d}.png", started)
    print(count, "frames at 30 frames per second in", frames)


# Catalog order doubles as the playback order. Validate against the names
# reported by the running editor as well as the actual files on disk.
FLEET = ("Pinhole", "Waymark", "Longwake", "Crosswind", "Ballast", "Farreach",
         "Breakline", "Parallax", "Longspan", "Havenframe", "Watchpost", "Driftward")
ROLL_CALL_SITES = ("FerryTransponder", "Lifeboat", "SlingRing", "BellTower", "Memorial")


# Names and map ids are independent of the runtime receipts. M5 follows the
# three rift arenas on the wire. The two assault roles share base meshes.
CATALOG_ROLES = (
    ("Sentinel", 0), ("Scout", 0), ("Heavy", 0), ("Skirmisher", 1), ("Raider", 1),
    ("Marauder", 2), ("Warden", 2), ("Ravager", 3), ("Overlord", 3),
    ("Needle", 7), ("Grafter", 7), ("Custodian", 7),
    ("Shardling", 4), ("Spireguard", 4), ("Mothership", 4), ("Husk", 5),
    ("Bulwark", 5), ("Siegebreaker", 5), ("Wisp", 6), ("Veilcaster", 6), ("Ascendant", 6),
    ("Harbinger", 0), ("ShieldDrone", 0),
)
CATALOG_SITES = (("M1", 0), ("M2", 1), ("M3", 2), ("M4", 3), ("M5", 7),
                 ("Vashar", 4), ("Korrath", 5), ("Sylith", 6))


def catalog_shots():
    shared = {"Harbinger": "Overlord", "ShieldDrone": "Skirmisher"}
    number = 0
    for name, sector in tuple((hull, 0) for hull in FLEET) + CATALOG_ROLES:
        for view in ("Chase", "Bow", "Beam", "Stern", "Underside"):
            yield (f"{number:03d}-{name}-{view}", sector, shared.get(name, name),
                   int(name in shared), int(view == "Chase"))
            number += 1
    for name, sector in CATALOG_SITES:
        for view in ("Approach", "Reverse"):
            yield f"{number:03d}-{name}-{view}", sector, "Waymark", 0, 1
            number += 1


def select_views(text, count):
    """Turn a list like 5,175-190 into sorted catalog numbers."""
    numbers = set()
    for part in text.split(","):
        match = re.fullmatch(r"(\d+)(?:-(\d+))?", part)
        first, last = (int(match[1]), int(match[2] or match[1])) if match else (1, 0)
        if first > last or last >= count:
            sys.exit(f"Select catalog views from 0 to {count - 1}, such as 5,175-190")
        numbers.update(range(first, last + 1))
    return sorted(numbers)


HUD_VARIANTS = {
    "720": (1280, 720, ()), "1440": (2560, 1440, ()),
    "115": (1920, 1080, ("-Hud115", "-HudKeys")),
    "130": (1920, 1080, ("-Hud130", "-HudKeys", "-HudPad")),
    "reduced": (1920, 1080, ("-HudReduced", "-HudVision")),
    "motion": (1920, 1080, ("-HudMotion",)),
}


def check_hud_gallery(engine, variant=None):
    require_assets()
    build(engine)
    run_id = time.time_ns()
    report = SAVED / f"HUDTests-{run_id}"
    tests = ["Dorbit.Flight.ContactOverlay", "Dorbit.Flight.Cockpit"]
    editor_job(engine, "HUDTests", "-nullrhi", f"-ExecCmds=Automation RunTests {'+'.join(tests)}; Quit",
               "-TestExit=Automation Test Queue Empty", f"-ReportExportPath={report}")
    results = json.loads((report / "index.json").read_text(encoding="utf-8-sig"))
    passed = {test["fullTestPath"] for test in results["tests"] if test["state"] == "Success"}
    if results["failed"] or not passed.issuperset(tests):
        sys.exit(f"Missing or failed cockpit tests. See {report}")
    frames = SAVED / f"HUDGallery-{run_id}"
    frames.mkdir(parents=True)
    started = time.time()
    width, height, flags = HUD_VARIANTS.get(variant, (1920, 1080, ()))
    log = editor_job(engine, "HUDGallery", "-game", "-DorbitSmoke", f"-DorbitHUDGallery={run_id}",
                     "-windowed", f"-ResX={width}", f"-ResY={height}", *flags, "-UseFixedTimeStep", "-FPS=60", timeout=360)
    shots = (["Calm", "Combat", "Critical", "Boss", "Hunt", "Entrance", "Rescue"] if variant != "motion" else
             [f"Frame-{frame:03d}" for frame in range(98)])
    if f"DORBIT_HUD_OK run={run_id} shots={len(shots)}" not in log:
        sys.exit("HUD gallery did not finish")
    check_catalog_images(frames, [f"{name}.png" for name in shots], started, size=(width, height))
    print("Cockpit tests passed and HUD stills captured in", frames)


def check_catalog(engine, views=None):
    shots = list(catalog_shots())
    selection = ()
    if views:
        shots = [shots[number] for number in select_views(views, len(shots))]
        selection = (f"-DorbitCatalogViews={views}",)
    require_assets()
    build(engine)
    run_id = time.time_ns()
    frames = SAVED / f"Catalog-{run_id}"
    frames.mkdir(parents=True)
    started = time.time()
    log = editor_job(engine, "Catalog", "-game", "-DorbitSmoke", f"-DorbitCatalog={run_id}",
                     *selection, "-windowed", *FULL_HD, "-UseFixedTimeStep", "-FPS=60", timeout=900)
    receipts = [f"DORBIT_CATALOG_SHOT {stem} map={sector} mesh={mesh} paint={paint} hud={hud}"
                for stem, sector, mesh, paint, hud in shots]
    receipts.append(f"DORBIT_CATALOG_OK run={run_id} shots={len(shots)}")
    if re.findall(r"DORBIT_CATALOG_(?:SHOT|OK)\b[^\r\n]*", log) != receipts:
        sys.exit("Catalog poses, meshes, HUD states or completion receipt missing or out of order")
    check_catalog_images(frames, [f"{shot[0]}.png" for shot in shots], started)
    print(len(shots), "staged 1080p catalog views in", frames)


def check_sector_motion(engine):
    require_assets()
    build(engine)
    run_id = time.time_ns()
    frames = SAVED / f"SectorMotion-{run_id}"
    frames.mkdir(parents=True)
    started = time.time()
    log = editor_job(engine, "SectorMotion", "-game", "-DorbitSmoke", f"-DorbitSectorMotion={run_id}",
                     "-windowed", *FULL_HD, "-UseFixedTimeStep", "-FPS=60", timeout=1200)
    receipts = []
    for site, sector in CATALOG_SITES[1:]:
        for view in ("Approach", "Reverse"):
            for tick in range(0, 120, 2):
                receipts.append(f"DORBIT_SECTOR_FRAME {len(receipts):03d} {site} {view} map={sector} tick={tick} hud=1")
    count = len(receipts)
    receipts.append(f"DORBIT_SECTOR_OK run={run_id} takes=14 frames={count}")
    if re.findall(r"DORBIT_SECTOR_(?:FRAME|OK)\b[^\r\n]*", log) != receipts:
        sys.exit("Sector motion frames or completion receipt missing or out of order")
    check_catalog_images(frames, [f"Frame-{i:03d}.png" for i in range(count)], started)
    print(count, "staged 1080p sector frames at 30 Hz in", frames)


def check_catalog_images(frames, expected, started, *, distinct=None, size=(1920, 1080)):
    errors = {path.name for path in frames.iterdir()} ^ set(expected)
    if errors:
        sys.exit(f"Unexpected or missing catalog files in {frames}: {sorted(errors)[:5]}")
    seen = {}
    for name in expected:
        path = frames / name
        check_capture(path, started, *size)
        data = path.read_bytes()
        if not data.startswith(b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR") or not data.endswith(
                b"\x00\x00\x00\x00IEND\xaeB\x60\x82"):
            sys.exit(f"Incomplete catalog PNG: {path}")
        if distinct is not None and name not in distinct:
            continue
        digest = hashlib.sha256(data).hexdigest()
        if digest in seen:
            sys.exit(f"Duplicate catalog image: {path} matches {seen[digest]}")
        seen[digest] = name


def gallery_probe(engine, option, folder, timeout):
    require_assets()
    build(engine)
    run_id = time.time_ns()
    frames = SAVED / f"{folder}-{run_id}"
    frames.mkdir(parents=True)
    started = time.time()
    log = editor_job(engine, option, "-game", "-DorbitSmoke", f"-Dorbit{option}={run_id}",
                     "-windowed", *FULL_HD, "-UseFixedTimeStep", "-FPS=60", timeout=timeout)
    return run_id, frames, started, log


# Completed frames after acquisition, first hit, shield loss, hull hit and kill.
CONTACT_CUES = (
    ("Skirmisher", ((0, 0, 1200, 2500), (14, 0, 1200, 2500), (24, 1, 304, 2276),
                    (37, 2, 0, 1460), (50, 3, 0, 340), (63, 4, 0, 0))),
    ("Shardling", ((120, 0, 2000, 4000), (134, 0, 2000, 4000), (144, 1, 1104, 3776),
                   (170, 3, 0, 2640), (183, 4, 0, 1520), (209, 6, 0, 0))),
)


def check_contact_motion(engine):
    run_id, frames, started, log = gallery_probe(engine, "ContactMotion", "ContactMotion", 900)
    stages = ("Free", "Lock", "Shield", "Break", "Hull", "Kill")
    receipts = [f"DORBIT_CONTACT_CUE frame={frame:03d} {name} {stage} shots={shots} shield={shield} hull={hull}"
                for name, cues in CONTACT_CUES for stage, (frame, shots, shield, hull) in zip(stages, cues, strict=True)]
    receipts.append(f"DORBIT_CONTACT_OK run={run_id} frames=240")
    if re.findall(r"DORBIT_CONTACT_(?:CUE|OK)\b[^\r\n]*", log) != receipts:
        sys.exit("Contact motion cues or receipt missing, incorrect or out of order")
    check_catalog_images(frames, [f"Frame-{i:03d}.png" for i in range(240)], started)
    print("Skirmisher and Shardling encounters at 30 FPS in", frames)


def check_banking(engine):
    run_id, frames, started, log = gallery_probe(engine, "Banking", "Banking", 900)
    stems = [f"{i*2+j:02d}-{hull}-{side}" for i, hull in enumerate(FLEET)
             for j, side in enumerate(("Left", "Right"))]
    receipts = [f"DORBIT_BANK_SHOT {stem} boost=1 fire=1 bar=1" for stem in stems]
    receipts.append(f"DORBIT_BANK_OK run={run_id} shots={len(stems)}")
    if re.findall(r"DORBIT_BANK_(?:SHOT|OK)\b[^\r\n]*", log) != receipts:
        sys.exit("Banking passes, HUD or completion receipt missing or out of order")
    check_catalog_images(frames, [f"{stem}.png" for stem in stems], started)
    print("Both banks at full boost with live laser fire for each hull in", frames)


def check_haven_motion(engine):
    run_id, frames, started, log = gallery_probe(engine, "HavenMotion", "Haven", 600)
    receipts = [f"DORBIT_HAVEN_FRAME {n:03d} tick={n * 2} bar={int(n >= 128)}" for n in range(150)]
    receipts.append(f"DORBIT_HAVEN_OK run={run_id} model=Havenframe slot=1 frames=150")
    if re.findall(r"DORBIT_HAVEN_(?:FRAME|OK)\b[^\r\n]*", log) != receipts:
        sys.exit("Havenframe launch, hotbar transition or completion receipt missing or out of order")
    names = [f"Launch-{n:03d}.png" for n in range(150)]
    # The pad and the chase hold can legitimately render repeated images.
    check_catalog_images(frames, names, started, distinct=set(names[4:129]))
    print("Staged Havenframe launch from berth 1 and HUD return at 30 FPS in", frames)


def check_fleet_motion(engine):
    require_assets()
    build(engine)
    run_id = time.time_ns()
    frames = SAVED / f"Fleet-{run_id}"
    sites = SAVED / f"RollCall-{run_id}"
    frames.mkdir(parents=True)
    sites.mkdir()
    started = time.time()
    log = editor_job(engine, "FleetMotion", "-game", "-DorbitSmoke", f"-DorbitFleetMotion={run_id}",
                     "-windowed", *FULL_HD, "-UseFixedTimeStep", "-FPS=60", timeout=600)
    receipts = [f"DORBIT_FLEET_CLIP {name} frames=30" for name in FLEET]
    receipts.extend(f"DORBIT_FLEET_SITE {name}" for name in ROLL_CALL_SITES)
    receipts.append(f"DORBIT_FLEET_OK hulls={len(FLEET)}")
    if re.findall(r"DORBIT_FLEET_(?:CLIP|SITE|OK)\b[^\r\n]*", log) != receipts:
        sys.exit("Fleet motion did not complete twelve clips and five Roll Call sites in order")
    expected = [f"{i:02d}-{name}-{frame:03d}.png"
                for i, name in enumerate(FLEET) for frame in range(30)]
    for folder, names in ((frames, expected), (sites, [f"{name}.png" for name in ROLL_CALL_SITES])):
        errors = {path.name for path in folder.iterdir()} ^ set(names)
        if errors:
            sys.exit(f"Unexpected or missing images in {folder}: {sorted(errors)[:5]}")
        check_images(folder, names, started)
    print("Twelve one-second flight clips at 30 frames per second in", frames)
    print("Five Roll Call close-ups in", sites)


def check_flight(log, saved, started, output=None):
    if "DORBIT_TRIAL_SMOKE_OK" not in log:
        sys.exit("Flight did not complete")
    check_images(saved, (f"{shot}.png" for shot in CAPTURES), started, output)


def check_capture(path, started, width=1920, height=1080):
    if not path.exists() or path.stat().st_mtime < started or path.stat().st_size < 4096:
        sys.exit(f"Missing or stale image: {path}")
    with path.open("rb") as stream:
        header = stream.read(24)
    if header[16:24] != width.to_bytes(4, "big") + height.to_bytes(4, "big"):
        sys.exit(f"Expected a {width} x {height} capture: {path}")
    print(path)


def package(engine):
    require_assets()
    build(engine)
    limit = quick_checks.worker_limit()
    options = [f"-ubtargs=-MaxParallelActions={limit}"] if limit else []
    cooker = " ".join(["-NoSplash -Unattended -NoSound -NoCrashDialog -NullRHI", *quick_checks.shader_options()])
    run(engine / "Build/BatchFiles/RunUAT.bat", "BuildCookRun", f"-project={GAME}",
        "-noP4", "-unattended", "-utf8output", "-platform=Win64", "-clientconfig=Development",
        "-build", "-cook", "-stage", "-pak", "-iostore", "-package", "-archive",
        f"-archivedirectory={ARCHIVE}", "-NoCompileEditor", "-nocompile", "-nodebuginfo",
        *options, f"-AdditionalCookerOptions={cooker}", timeout=7200)
    require_package()
    print("Launch", WINDOWS / "Dorbit.exe")


def map_colliders(station, sector):
    # Mirror FlightSector::BuildStation and MapOne::BuildField. Runtime units are cm.
    def point(position, origin=(0, 0, 0)):
        x, y, z = (a + b for a, b in zip(position, origin, strict=True))
        return (45 - z) * 100, x * 100, y * 100

    for boxes, origin in ((station, (-38, -8, 0)), (sector["boxes"], (0, 0, 0))):
        for box in boxes:
            x, y, z = box["size"]
            yield (*point(box["position"], origin), z * 50, x * 50, y * 50, 0)
    for sphere in sector["spheres"]:
        yield (*point(sphere["position"]), 0, 0, 0, sphere["radius"] * 100)
    for group in sector["groups"]:
        if group["kind"] == "physical":
            for pose, radius in zip(group["instances"], group["radii"], strict=True):
                yield (*point(pose[:3]), 0, 0, 0, radius * 100)


def collision_text(station, sector):
    rows = list(map_colliders(station, sector))
    return f"MapOne1 {len(rows)}\n" + "".join(" ".join(map(str, row)) + "\n" for row in rows)


def server_map():
    if not (SCENE / "map1.json").is_file():
        sys.exit("Run the export task before regenerating the server map.")
    station = json.loads((SCENE / "sector/outpost-01-collision.json").read_text(encoding="utf-8"))
    sector = json.loads((SCENE / "map1.json").read_text(encoding="utf-8"))
    output = PROJECT / "Server/map1.colliders"
    output.write_text(collision_text(station, sector), encoding="ascii", newline="\n")
    print(output)


def build_server(zig=None):
    if zig:
        compiler = [Path(zig).resolve(), "c++", "-target", "x86_64-linux-musl", "-static",
                    "-fno-exceptions", "-fno-rtti", "-DDORBIT_PRIVATE_ONLY"]
    elif sys.platform == "linux":
        compiler = ["c++"]
    else:
        sys.exit("Run the server task on Linux or supply --zig PATH to cross-compile from Windows.")
    binary = ARCHIVE / "Linux/DorbitServer"
    binary.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(PROJECT / "Server/map1.colliders", binary.with_name("map1.colliders"))
    run(*compiler, "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", "-o", binary,
        PROJECT / "Server/FlightServer.cpp", *([] if zig else ["-lcrypto"]))
    print("Server", binary)


def diagnose_startup(root, log):
    if log.is_file() and log.stat().st_size:
        return
    game = root / GAME_EXE
    print(f"No Unreal startup log at {log}. Check Windows events and antivirus history for {game}.",
          file=sys.stderr, flush=True)
    try:
        digest = hashlib.sha256()
        with game.open("rb") as stream:
            for block in iter(lambda: stream.read(1024 * 1024), b""):
                digest.update(block)
        print("Game SHA-256", digest.hexdigest(), file=sys.stderr, flush=True)
    except OSError as error:
        print(f"Cannot read game executable: {error}", file=sys.stderr, flush=True)


def require_package():
    for path in ("Dorbit.exe", GAME_EXE, "Dorbit/Content/Paks/Dorbit-Windows.utoc",
                 "Dorbit/Content/Paks/Dorbit-Windows.ucas", "Dorbit/Content/Paks/Dorbit-Windows.pak"):
        if not (WINDOWS / path).is_file() or not (WINDOWS / path).stat().st_size:
            sys.exit(f"Missing {path}. Run the package task first.")


def same_contents(original, candidate):
    # Compare large IoStore containers in bounded chunks, even if timestamps match.
    with original.open("rb") as left, candidate.open("rb") as right:
        while chunk := left.read(1024 * 1024):
            if chunk != right.read(len(chunk)):
                return False
        return not right.read(1)


def compare_release(source, root):
    # Match the copied check's payload. Never enter an existing player's Saved directory.
    def entries(folder):
        return {p.name for p in folder.iterdir() if p.name.lower() != "saved" and p.suffix.lower() != ".pdb"}

    expected = entries(source)
    differences = expected ^ entries(root)
    if differences:
        sys.exit(f"Installed file list differs from {source}: {min(differences)}")
    for name in sorted(expected):
        original, candidate = source / name, root / name
        if candidate.resolve() != candidate or original.resolve() != original:
            sys.exit(f"Expected an unchanged release without links: {candidate}")
        if original.is_dir() and candidate.is_dir():
            compare_release(original, candidate)
        elif not (original.is_file() and candidate.is_file() and same_contents(original, candidate)):
            sys.exit(f"Installed file differs from {original}: {candidate}")


def installed_package(directory):
    if not directory.is_absolute() or not directory.is_dir():
        sys.exit("--installed requires an absolute path to the Windows package directory.")
    root = directory.resolve()
    if SAVED.resolve().is_relative_to(root):
        sys.exit("The installed package cannot contain the check's output directory.")
    # UE quotes Windows arguments containing spaces, but stops unquoted values at ',' or ')'.
    if " " not in str(SAVED) and any(char in str(SAVED) for char in ",)"):
        sys.exit(f"Unreal would truncate the temporary -UserDir path under {SAVED}.")
    source = WINDOWS.resolve()
    if not root.samefile(source):
        compare_release(source, root)
    return root


def check_images(captures, names, started, output=None):
    for name in names:
        capture = captures / name
        check_capture(capture, started)
        if output is not None and captures != output:
            shutil.copyfile(capture, output / name)


def check_journey(launch, captures, output=None):
    saved = None
    for returning, mode in enumerate(("DorbitJourney", "DorbitReturn")):
        started = time.time()
        content = launch(mode)
        receipt = re.search(rf"DORBIT_UPGRADE_OK returning={returning} credits=(\d+) rounds=(\d+) revision=(\d+)\b",
                            content)
        if not receipt or receipt[3] != "20" or int(receipt[2]) not in range(9906, 9923, 2):
            sys.exit(f"Upgrade did not complete. See the {mode} log.")
        if returning:
            if saved != receipt.groups():
                sys.exit("Guest balance, ammo or loadout changed across restart.")
            if not re.search(r"DORBIT_ROUTES_OK jumps=7 map=0\b", content):
                sys.exit("Sector route did not complete. See the DorbitReturn log.")
            if not re.search(r"DORBIT_ARENA_OK map=4 wave=1 active=3 cruise_blocked=keyboard,pad\b", content):
                sys.exit("Gate arena did not complete. See the DorbitReturn log.")
            names = [f"Sector{sector}.png" for sector in range(2, 6)]
            names.extend(["Arena.png", "ArenaLocal.png", "ArenaNetwork.png", "LongspanLasers.png", "LongspanGenerators.png"])
        else:
            saved = receipt.groups()
            names = ("Forecast.png", "Collectors.png", "Cargo.png", "Boosts.png", "Shipyard.png")
        check_images(captures, names, started, output or SAVED)


def check_crew(launch, captures, output=None):
    saved = None
    for returning, mode in enumerate(("DorbitCrew", "DorbitCrewReturn")):
        started = time.time()
        content = launch(mode)
        receipt = re.search(rf"DORBIT_CREW_OK returning={returning} step=1 tracked=0 hunts=3 credits=(\d+) revision=(\d+)\b",
                            content)
        if not receipt or int(receipt[1]) != 18300 or int(receipt[2]) < 4:
            sys.exit(f"Campaign flight did not complete. See the {mode} log.")
        if not returning and "DORBIT_GUIDANCE_OK pad_job=1 cancel=1 story_gate=1" not in content:
            sys.exit("Missing controller job or campaign gate approach.")
        if returning and receipt.groups() != saved:
            sys.exit("Campaign reward or revision changed across restart.")
        saved = receipt.groups()
        if returning and not re.search(r"DORBIT_INTERCEPT_OK memory=1 contacts=6\b", content):
            sys.exit("Campaign intercept or memory recovery did not complete.")
        if returning and "DORBIT_ARCHIVE_OK map=7 slot=0 speech=0" not in content:
            sys.exit("Missing muted remote expedition report.")
        names = ("CrewReturn.png", "LostMemory.png", "FirstLight.png", "DefenseScan.png", "RemoteReport.png") if returning else (
            "HuntBoard.png", "HuntsDocked.png", "HuntsFlight.png", "Journal.png", "RollCall.png", "CrewJump.png")
        check_images(captures, names, started, output or SAVED)


def check_campaign_log(log, resume):
    channels = ("Public", "Private")
    receipts = re.findall(r"DORBIT_STORY_OK channel=(\w+) resume=(\d+)\b", log)
    if receipts != [(channel, str(int(resume))) for channel in channels]:
        sys.exit("Missing campaign save or debrief. See the story log.")
    for channel in channels:
        rows = re.findall(rf"DORBIT_MISSION {channel} (\d+) (\w+) tick=(\d+)\b", log)
        expected = range(47, 65) if resume else range(1, 47)
        if [int(row[0]) for row in rows] != list(expected):
            sys.exit(f"Incomplete or out-of-order campaign for {channel}.")
        print(channel, rows[0][1], "through", rows[-1][1], rows[-1][2], "simulated ticks")


def check_preferences():
    """Edit a temporary guest's settings through F6 and F5, then fly with the restored controls."""
    require_package()
    run_id = time.time_ns()
    output = SAVED / f"Preferences-{run_id}"
    output.mkdir(parents=True)
    with tempfile.TemporaryDirectory(prefix="DorbitPreferences-") as directory:
        root = Path(directory) / "Windows"
        shutil.copytree(WINDOWS, root, ignore=shutil.ignore_patterns("*.pdb", "Saved"))
        profile = Path(directory) / "Profile"
        profile.mkdir()
        seen = set()
        survey = tuple(f"Survey{size}{device}" for size in (115, 130) for device in ("Keys", "Pad"))
        for reload, shots in enumerate((("Mixer", "Vision", "Bindings", "HUD115", "Graphics"), ("HUD130", *survey))):
            started = time.time()
            log = package_job(root, output, "Preferences", "-DorbitMenu", "-DorbitPreferences",
                              f"-DorbitJourneyId={run_id}", f"-UserDir={profile}",
                              "-windowed", *FULL_HD, "-UseFixedTimeStep", "-FPS=60",
                              *(["-DorbitReload"] if reload else []))
            expected = (f"OK reload={reload} forward=H hudKey=W master=90 effects=60 ambience=50 engine=50 "
                        "music=40 vision=1 symbols=1 quality=0 cap=117 hud=130 radar=1")
            flight = f"HUD scale={130 if reload else 115} target=1 radio=1 hunt=1"
            if re.findall(r"DORBIT_PREFERENCES_([^\r\n]*)", log) != [flight, expected]:
                sys.exit(f"Unexpected preferences result. See the logs in {output}")
            for shot in shots:
                source = profile / "Saved" / f"{shot}.png"
                check_capture(source, started)
                data = source.read_bytes()
                digest = hashlib.sha256(data).digest()
                if not data.startswith(b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR") or digest in seen:
                    sys.exit(f"Invalid or duplicate preferences capture: {source}")
                seen.add(digest)
                shutil.copyfile(source, output / source.name)
    print("Settings and restored flight captures in", output)


SERVICE_SHOTS = ("Hull", "Swap", "Plan", "Quote", "Fitted", "Contract", "Automation", "Preview", "Berth", "Palette", "Hotbar",
                 "Picker", "Layout")


def check_services():
    """Probe the cooked pointer path with a fresh staged guest at each resolution."""
    require_package()
    run_id = time.time_ns()
    folder = SAVED / f"Services-{run_id}"
    folder.mkdir(parents=True)
    with tempfile.TemporaryDirectory(prefix="DorbitServices-") as directory:
        root = Path(directory) / "Windows"
        shutil.copytree(WINDOWS, root, ignore=shutil.ignore_patterns("*.pdb", "Saved"))
        for width, height in ((1920, 1080), (1280, 720)):
            size = f"{width}x{height}"
            profile = Path(directory) / size
            profile.mkdir()
            output = folder / size
            output.mkdir()
            started = time.time()
            log = package_job(root, output, "Services", "-DorbitMenu", "-DorbitServices",
                              f"-DorbitJourneyId={run_id}", f"-UserDir={profile}",
                              "-windowed", f"-ResX={width}", f"-ResY={height}", "-UseFixedTimeStep", "-FPS=60")
            receipts = re.findall(r"DORBIT_SERVICES_(?:FAIL|OK)\b[^\r\n]*", log)
            if (receipts != [f"DORBIT_SERVICES_OK width={width} height={height} revision=11 credits=20000"] or
                    re.findall(r"DORBIT_SERVICE_SHOT (\w+)", log) != list(SERVICE_SHOTS)):
                sys.exit(f"Incomplete pointer check at {size}. See the Services log in {output}")
            for shot in SERVICE_SHOTS:
                source = profile / "Saved" / f"Services{shot}.png"
                check_capture(source, started, width, height)
                with source.open("rb") as stream:
                    if stream.read(16) != b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR":
                        sys.exit(f"Invalid PNG header: {source}")
                shutil.copyfile(source, output / source.name)
            print("Station pointer captures in", output)


def cockpit_missions():
    catalog = (PROJECT / "Source/Dorbit/CampaignCatalog.h").read_text("utf-8")
    ids = re.findall(r'^\s*"(\w+)", "[^"]+", Contacts\[\d+\], Type::', catalog, re.M)
    if len(set(ids)) != 64 or len(ids) != 64 or ids[46] != "night_shift" or ids[-1] != "open_channel":
        sys.exit("Unexpected campaign catalogue.")
    return ids


def check_cockpit_log(log, channel, part, missions, balance):
    rows = iter(re.findall(r"DORBIT_COCKPIT_([^\r\n]*)", log))
    start, stop = ((0, 46), (46, 64), (64, 64))[part]

    def expect(pattern):
        row = next(rows, "")
        match = re.fullmatch(pattern, row)
        if not match:
            sys.exit(f"Campaign {channel} part {part} expected {pattern}, got {row!r}")
        return tuple(map(int, match.groups()))

    def saved():
        return f"revision={balance[0]} credits={balance[1]}"

    expect(f"OPEN {channel} part={part} step={start} {saved()}")
    tick = 0
    for index in range(start, stop):
        expect(f"PAGE {channel} {index+1} {missions[index]} {saved()}")
        if index == 63:
            expect(f"CHOICE {channel}")
        at, revision, credits = expect(rf"EARNED {channel} {index+1} tick=(\d+) revision=(\d+) credits=(\d+)")
        if not tick < at <= 360000 or revision < balance[0]:
            sys.exit(f"Campaign {channel} invalid tick or revision at stage {index+1}.")
        tick, balance = at, (revision, credits)
    expect(f"OK {channel} part={part} step={stop} {saved()}")
    if next(rows, None) is not None:
        sys.exit(f"Extra campaign receipts for {channel}.")
    names = [f"Stage-{i+1:03d}.png" for i in range(start, stop)]
    extras = (("Opening", "Flight-034"),
              ("Resume", "History", "Flight-064", "Choice", "EndingFlight", "Ending"),
              ("ReopenedFlight", "Reopened", "ReopenedHistory"))
    return balance, names + [name + ".png" for name in extras[part]]


def check_campaign_cockpit():
    """Earn and display every campaign step, then reopen each saved ending."""
    require_package()
    missions = cockpit_missions()
    run_id = time.time_ns()
    folder = SAVED / f"CampaignCockpit-{run_id}"
    with tempfile.TemporaryDirectory(prefix="DorbitCockpit-") as directory:
        root = Path(directory) / "Windows"
        shutil.copytree(WINDOWS, root, ignore=shutil.ignore_patterns("*.pdb", "Saved"))
        for channel in ("Public", "Private"):
            profile = Path(directory) / channel
            profile.mkdir()
            balance = (0, 0)
            for part in range(3):
                output = folder / channel / str(part)
                output.mkdir(parents=True)
                started = time.time()
                log = package_job(root, output, "Cockpit", "-DorbitCrew", f"-DorbitCockpit={channel}",
                                  f"-DorbitCampaignPart={part}", f"-DorbitJourneyId={run_id}", f"-UserDir={profile}",
                                  "-windowed", *FULL_HD, "-UseFixedTimeStep", "-FPS=60")
                balance, names = check_cockpit_log(log, channel, part, missions, balance)
                check_images(profile / "Saved", names, started, output)
    print("Campaign HUD and journal captures in", folder)


def check_campaign():
    """Run the cooked authority twice against the same disposable saves."""
    require_package()
    run_id = time.time_ns()
    folder = SAVED / f"Campaign-{run_id}"
    folder.mkdir(parents=True)
    with tempfile.TemporaryDirectory(prefix="DorbitStory-") as directory:
        root = Path(directory) / "Windows"
        shutil.copytree(WINDOWS, root, ignore=shutil.ignore_patterns("*.pdb", "Saved"))
        for resume in (False, True):
            extra = ["-DorbitResumeCampaign"] if resume else []
            log = package_job(root, folder, "CampaignReturn" if resume else "CampaignFresh",
                              "-DorbitCrew", "-DorbitStoryCheck", "-windowed", *FULL_HD,
                              f"-DorbitJourneyId={run_id}", f"-DorbitCampaignRun={run_id}", *extra)
            check_campaign_log(log, resume)


def check_departure():
    """Capture a continuous scripted Windows journey from the pad through a live kill."""
    require_package()
    run_id = time.time_ns()
    folder = SAVED / f"Hunt-{run_id}"
    folder.mkdir(parents=True)
    with tempfile.TemporaryDirectory(prefix="DorbitHunt-") as directory:
        root = Path(directory) / "Windows"
        shutil.copytree(WINDOWS, root, ignore=shutil.ignore_patterns("*.pdb", "Saved"))
        frames = root / "Dorbit/Saved" / folder.name
        frames.mkdir(parents=True)
        started = time.time()
        log = package_job(root, folder, "Hunt", "-DorbitJourney", "-DorbitBayShot",
                          f"-DorbitJourneyId={run_id}", f"-DorbitHuntRun={run_id}",
                          "-windowed", *FULL_HD, "-UseFixedTimeStep", "-FPS=60")
        match = re.search(r"DORBIT_HUNT_OK frames=(\d+) kills=1\b", log)
        if not match or not 128 <= int(match[1]) <= 1800:
            sys.exit("Incomplete departure and hunt.")
        check_images(frames, (f"Frame-{i:04d}.png" for i in range(int(match[1]))), started, folder)
    print(match[1], "frames at 30 frames per second in", folder)


BOSS_CUES = (
    (0, "Shield", 0, 30000, 70000), (30, "ShieldHit", 0, 15000, 70000),
    (52, "Barrier", 3, 30000, 70000), (74, "Blocked", 3, 30000, 70000),
    (99, "DroneOne", 2, 30000, 70000), (121, "DroneTwo", 1, 30000, 70000),
    (143, "Exposed", 0, 0, 70000), (168, "HullHit", 0, 0, 35000),
    (196, "Destruction", 0, 0, 0),
)


def check_boss_result(log, frames, started, folder):
    receipts = re.findall(r"DORBIT_BOSS_(?:CUE|OK)[^\r\n]*", log)
    expected = [f"DORBIT_BOSS_CUE frame={frame} name={name} drones={drones} shield={shield} hull={hull}"
                for frame, name, drones, shield, hull in BOSS_CUES]
    expected.append("DORBIT_BOSS_OK frames=240 ticks=480 volleys=8 victory=15 hud=1")
    if receipts != expected:
        sys.exit("Boss cues or victory receipt missing or out of order. See the Boss log.")
    names = [f"Frame-{i:03d}.png" for i in range(240)]
    if sorted(path.name for path in frames.glob("Frame-*.png")) != names:
        sys.exit("Expected 240 consecutive boss frames")
    cue_frames = {cue[0] for cue in BOSS_CUES}
    fingerprints = set()
    for i, name in enumerate(names):
        image = frames / name
        check_capture(image, started)
        with image.open("rb") as stream:
            if stream.read(8) != b"\x89PNG\r\n\x1a\n":
                sys.exit(f"Invalid PNG: {image}")
            stream.seek(-12, os.SEEK_END)
            if stream.read() != b"\x00\x00\x00\x00IEND\xaeB\x60\x82":
                sys.exit(f"Incomplete PNG: {image}")
        if i in cue_frames:
            fingerprints.add(hashlib.sha256(image.read_bytes()).digest())
    if len(fingerprints) != len(cue_frames):
        sys.exit("Repeated boss cue image")
    for name in names:
        shutil.copyfile(frames / name, folder / name)


def check_boss_motion():
    require_package()
    run_id = time.time_ns()
    folder = SAVED / f"Boss-{run_id}"
    folder.mkdir(parents=True)
    with tempfile.TemporaryDirectory(prefix="DorbitBoss-") as directory:
        root = Path(directory) / "Windows"
        shutil.copytree(WINDOWS, root, ignore=shutil.ignore_patterns("*.pdb", "Saved"))
        frames = root / "Dorbit/Saved" / folder.name
        frames.mkdir(parents=True)
        started = time.time()
        log = package_job(root, folder, "Boss", "-DorbitOutpost", "-DorbitCrew",
                          f"-DorbitJourneyId={run_id}", f"-DorbitBossMotion={run_id}",
                          "-windowed", *FULL_HD, "-UseFixedTimeStep", "-FPS=60")
        check_boss_result(log, frames, started, folder)
    print("240 boss frames at 30 frames per second in", folder)



def check_approach_motion():
    """Keep the rendered approach outside the disposable pilot's save directory."""
    require_package()
    run_id = time.time_ns()
    folder = SAVED / f"Approach-{run_id}"
    folder.mkdir(parents=True)
    with tempfile.TemporaryDirectory(prefix="DorbitApproach-") as directory:
        root = Path(directory) / "Windows"
        shutil.copytree(WINDOWS, root, ignore=shutil.ignore_patterns("*.pdb", "Saved"))
        frames = root / "Dorbit/Saved" / folder.name
        frames.mkdir(parents=True)
        started = time.time()
        log = package_job(root, folder, "Approach", "-DorbitOutpost", "-DorbitCrew",
                          f"-DorbitJourneyId={run_id}", f"-DorbitApproach={run_id}",
                          "-windowed", *FULL_HD, "-UseFixedTimeStep", "-FPS=60")
        match = re.search(r"DORBIT_APPROACH_OK frames=(\d+) interrupted=1 steering=1\b", log)
        if (not match or not 1 <= int(match[1]) <= 2250 or
                re.findall(r"DORBIT_STOP lane=(\w+)[^\r\n]*?\ballLanes=(\d+)", log) !=
                [("Alpha", "1"), ("Bravo", "1")] or
                "DORBIT_DEFENSE_OK" not in log):
            sys.exit("Incomplete two-lane approach. See the Approach log.")
        check_images(frames, (f"Frame-{i:04d}.png" for i in range(int(match[1]))), started, folder)
    print(match[1], "frames at 30 frames per second in", folder)


def check_outpost(engine):
    require_assets()
    build(engine)
    run_id = time.time_ns()
    # Reserve a new crew automation directory. Never resume an existing pilot.
    (SAVED / "DorbitUE/Automation/Crew" / str(run_id)).mkdir(parents=True)
    started = time.time()
    log = editor_job(engine, "DorbitOutpost", "-game", "-DorbitCrew", "-DorbitOutpost",
                     f"-DorbitJourneyId={run_id}", "-windowed", *FULL_HD, "-UseFixedTimeStep", "-FPS=60", timeout=300)
    check_outpost_result(log, SAVED, started)


def check_outpost_result(log, captures, started, output=None):
    if not re.search(r"DORBIT_OUTPOST_OK hunter=1 quartermaster=1 credits=17750 revision=4 wave=1 scouts=3 lane=[123]\b", log):
        sys.exit("Outpost flight did not complete. See the DorbitOutpost log.")
    if not re.search(r"DORBIT_DEFENSE_OK waves=4 drones=3 exposed=1 victory=15 defeat=1 jam=600\b", log):
        sys.exit("Outpost flight did not verify both defense outcomes. See the DorbitOutpost log.")
    check_images(captures, ("Engineering.png", "Utilities.png", "Assault.png", "DefenseArrival.png", "AssaultWave2.png",
                            "AssaultWave3.png", "Harbinger.png", "HarbingerBarrier.png", "HarbingerExposed.png",
                            "OutpostVictory.png", "OutpostDefeat.png"), started, output)
    # Older installed packages used for rollback have only the staged arrival.
    if "DORBIT_APPROACH_OK" in log:
        check_images(captures, ("AlphaSide.png", "BravoArrival.png", "BravoSide.png"), started, output)


STATION_PAGES = ("Foundry", "Upgrade", "Robots", "Shipping", "Forecast", "Cargo", "Boosts",
                 "Armory", "Extras", "Utilities", "Engineering", "Research", "Hunts", "Campaign", "RollCall", "Galaxy", "Services")
PAGE_STATES = ("Hover", "Focus", "Disabled", "Empty", "Full")


def check_menu_gallery(engine, page=None):
    require_assets()
    build(engine)
    run_id = time.time_ns()
    frames = SAVED / f"Console-{run_id}"
    main = ["Overview", "Shipyard", "Lasers", "Generators"]
    sizes = [(1920, 1080), (1280, 720)] if page else [(1920, 1080), (1280, 720), (2560, 1440)]
    index = STATION_PAGES.index(page) if page else -1
    pages = [page] if page else STATION_PAGES
    for width, height in sizes:
        folder = frames / str(width)
        folder.mkdir(parents=True)
        started = time.time()
        common = ("-game", "-DorbitMenu", f"-DorbitMenuGallery={run_id}", "-windowed",
                  f"-ResX={width}", f"-ResY={height}", "-ForceRes", "-UseFixedTimeStep", "-FPS=60")
        shots = []
        if not page:
            if width == 1920:
                (frames / "Switch").mkdir()
                (frames / "Launch").mkdir()
            log = editor_job(engine, f"Console{width}", *common, f"-DorbitJourneyId={run_id + width}", timeout=480)
            shots += [f"{name}-Hover" for name in main]
            shots += [f"{name}-{state}" for state in ("Focus", "Disabled") for name in main]
            shots += ["Services", "Armory", "Foundry", "Robots", "Forecast", "Research", "Extras", "Shipping",
                      "Cargo", "Boosts", "Campaign", "RollCall", "Hunts", "Galaxy", "Engineering", "Settings",
                      "Connection", "Quit", "Reset"]
            shots += [f"Hull-{name}" for name in FLEET]
            shots += ["Overview-ShipHint", "Shipyard-ShipHint"]
            if width == 1920:
                shots += [f"Frame-{frame:03d}" for frame in range(30)]
                for i in range(12):
                    check_capture(frames / "Switch" / f"Hull-{i:02d}.png", started)
                shots += [f"Hull-{i:02d}" for i in range(12)]
                shots += [f"Orbit-{angle:03d}" for angle in range(0, 360, 45)]
                shots += ["Near", "Far", "Low", "Reduced"]
                shots += [f"Turn-{frame:03d}" for frame in range(30)]
                for step in (0, 12, 20, 21, 26, 32, 44, 56, 80):
                    check_capture(frames / "Launch" / f"Door-{step:03d}.png", started)
            if f"DORBIT_CONSOLE_OK run={run_id} width={width} shots={len(shots)}" not in log:
                sys.exit(f"Station console gallery incomplete. See {folder}")
        # Keep the mutable service snapshots separate from the staged fleet
        # and launch sequence. Both invocations have their own bounded probe.
        log = editor_job(engine, f"Pages{width}", *common, "-DorbitPages", f"-DorbitPage={index}",
                         f"-DorbitJourneyId={run_id + width + 1}", timeout=480)
        if width == 1920:
            for name in pages:
                times = re.findall(rf"DORBIT_PAGE_GPU,{name},(\d+),([\d.]+)", log)
                if [int(frame) for frame, _ in times] != list(range(30, 80)) or not all(float(ms) > 0 for _, ms in times):
                    sys.exit(f"Missing GPU timings for {name}")
        service_shots = [f"{name}-{state}" for name in pages for state in PAGE_STATES]
        shots += service_shots
        if (f"DORBIT_CONSOLE_OK run={run_id} width={width} shots={len(service_shots)}" not in log or
                set(folder.iterdir()) != {folder / f"{shot}.png" for shot in shots}):
            sys.exit(f"Station console gallery incomplete. See {folder}")
        stills = set()
        for shot in shots:
            path = folder / f"{shot}.png"
            check_capture(path, started, width, height)
            data = path.read_bytes()
            if not data.endswith(b"\x00\x00\x00\x00IEND\xaeB\x60\x82") or (not shot.startswith("Frame-") and data in stills):
                sys.exit(f"Incomplete or repeated console image: {path}")
            if not shot.startswith("Frame-"):
                stills.add(data)
    print("Station console gallery:", frames)


def check_menu(engine):
    require_assets()
    build(engine)
    started = time.time()
    log = editor_job(engine, "DorbitMenu", "-game", "-DorbitMenu", f"-DorbitJourneyId={time.time_ns()}",
                     "-windowed", *FULL_HD, "-UseFixedTimeStep", "-FPS=60")
    check_menu_result(log, SAVED, started)


def check_menu_result(log, captures, started, output=None):
    if not re.search(r"DORBIT_MENU_OK invalid_port=1 guest=1 resumed=1 preflight=1 cockpit=1 chart=1\b", log):
        sys.exit("Main menu did not complete. See the DorbitMenu log.")
    check_images(captures, ("MainMenu.png", "Connection.png", "Preflight.png", "FirstFlight.png",
                            "Cockpit.png", "Quickslots.png", "SectorChart.png", "NetworkChart.png", "NetworkRoute.png", "Discovery.png", "Radar.png"), started, output)
    if ("DORBIT_RESET_OK escape=1 expiry=1 confirmed=1 docked=1" not in log or
            "DORBIT_POINTER pad=0 cursor=1" not in log or "DORBIT_CHART_INPUT" not in log or
            "pad=1 retarget=1" not in log):
        sys.exit("Main menu reset, pad or chart check incomplete.")
    check_images(captures, ("GuestReset.png", "ChartDrag.png"), started, output)


def check_editor_journey(engine, crew=False, route_motion=False):
    require_assets()
    build(engine)
    run_id = time.time_ns()
    if route_motion:
        frames = SAVED / f"Route-{run_id}"
        frames.mkdir(parents=True)
        started = time.time()

    def launch(mode):
        extra = (f"-DorbitRouteMotion={run_id}",) if route_motion and mode == "DorbitReturn" else ()
        return editor_job(engine, mode, "-game", "-" + mode, f"-DorbitJourneyId={run_id}",
                          *extra, "-windowed", *FULL_HD, "-UseFixedTimeStep", "-FPS=60")

    if crew:
        check_crew(launch, SAVED)
    else:
        check_journey(launch, SAVED)
        if route_motion:
            for frame in range(150):
                check_capture(frames / f"Frame-{frame:03d}.png", started)
            print("Thirty frames each for M2, M3, M4, M5 and Vashar in", frames)


def require_issued_pilot(endpoint, variable="DORBIT_PILOT_FILE"):
    match = re.fullmatch(r"127\.0\.0\.1:([1-9][0-9]{0,4})", endpoint)
    if not match or int(match[1]) > 65535:
        sys.exit("Issued checks require 127.0.0.1 and a valid port.")
    credential = Path(os.environ.get(variable, ""))
    try:
        valid = credential.is_absolute() and credential.is_file()
    except OSError:
        valid = False
    if not valid:
        sys.exit(f"Set {variable} to an absolute path to a disposable pilot file.")
    return match[1]


def check_session(engine, endpoint, mode):
    port = require_issued_pilot(endpoint)
    if mode == "trade":
        require_issued_pilot(endpoint, "DORBIT_TRADE_PILOT_FILE")
        if os.path.samefile(os.environ["DORBIT_PILOT_FILE"], os.environ["DORBIT_TRADE_PILOT_FILE"]):
            sys.exit("Set DORBIT_TRADE_PILOT_FILE to a different disposable pilot file.")
    require_assets()
    build(engine)
    with tempfile.TemporaryDirectory(prefix="dorbit-session-") as profile:
        resolution = FULL_HD if mode in ("trade", "rejoin") else ("-ResX=960", "-ResY=540")
        started = time.time()
        log = editor_job(engine, f"Session-{mode}", "-game", f"-DorbitSession={mode}", f"-DorbitSessionPort={port}",
                         f"-DorbitJourneyId={time.time_ns()}", f"-UserDir={profile}",
                         "-windowed", *resolution, timeout=300)
        check_session_receipts(log, mode)
        if mode == "trade":
            check_images(Path(profile), ("Trade.png", "TradePreflight.png"), started, SAVED)
        elif mode == "rejoin":
            check_images(Path(profile), ("RejoinM2.png", "RejoinM1.png"), started, SAVED)


def check_session_receipts(log, mode):
    outcome = {"accepted": ["ACCEPTED", "DISCONNECTED"], "rejected": ["REJECTED"], "lost": ["LOST_JOINED", "LOST"],
               "rejoin": ["PURCHASED", "M2_LOCK", "DISCONNECTED", "M1_HELD", "M1_FLYING", "DISCONNECTED"],
               "trade": ["INVITE_CANCELLED", "OFFER_CANCELLED", "BERTH_JOINED", "BERTH_RECONFIRMED",
                         "BERTH_CANCELLED", "BERTH_ACCEPTED", "BERTH_PARTNER_LEFT", "DISCONNECTED"]}
    receipts = re.findall(r"LogMenuSession: Display: DORBIT_SESSION_(\S+)", log)
    if receipts != ["PARKED", *outcome[mode], "RESUMED_OK"] or (mode == "rejected" and "Joined as pilot" in log):
        sys.exit("Missing or unexpected menu session receipts.")
    print("Menu session:", *receipts)


def issued_args(endpoint, mode, profile):
    return [f"-DorbitIssued={mode}", f"-FlightServer={endpoint}", f"-UserDir={profile}",
            "-windowed", "-ResX=960", "-ResY=540"]


def check_issued(engine, endpoint, mode):
    require_issued_pilot(endpoint)
    require_assets()
    build(engine)
    with tempfile.TemporaryDirectory(prefix="dorbit-issued-") as profile:
        log = editor_job(engine, "Issued", "-game", *issued_args(endpoint, mode, profile),
                         offline_audio=mode == "accepted", timeout=300)
    check_issued_log(log, mode)


def check_issued_log(log, mode):
    expected = (["DOCK", "REJOIN", "CLICK", "LASER", "DAMAGE", "DRIVE", "BELL", "SPACE", "MUSIC", "THREAT", "MUTED", "VOICE", "ACCEPTED_OK"] if mode == "accepted"
                else ["CLOSED", "CLOSED", "REJECTED_OK"])
    receipts = re.findall(r"LogIssuedFlight: Display: DORBIT_ISSUED_(\S+)", log)
    if receipts != expected or (mode == "rejected" and "Joined as pilot" in log):
        sys.exit("Missing or unexpected issued flight receipts.")
    print("Issued flight:", *receipts)


def check_package(installed=None, issued=None, endpoint=None):
    if issued:
        require_issued_pilot(endpoint)
    require_package()
    if installed is not None:
        root = installed_package(installed)
        output = SAVED / f"Installed-{time.time_ns()}"
        output.mkdir(parents=True)
        print("Installed package", root, "results in", output, flush=True)
        with tempfile.TemporaryDirectory(prefix="Profile-", dir=output) as profile:
            check_package_flights(root, output, Path(profile), issued, endpoint)
        return

    SAVED.mkdir(exist_ok=True)
    # Test the bootstrap executable from a clean directory, with no loose project content.
    with tempfile.TemporaryDirectory(prefix="DorbitFlight-") as directory:
        root = Path(directory) / "Windows"
        shutil.copytree(WINDOWS, root, ignore=shutil.ignore_patterns("*.pdb", "Saved"))
        profile = None
        if issued:
            profile = Path(directory) / "Profile"
            profile.mkdir()
        check_package_flights(root, SAVED, profile, issued, endpoint)


def package_job(root, output, name, *args, offline_audio=False):
    log = output / f"{name}-{time.time_ns()}.log"
    print("Packaged flight log", log, flush=True)
    try:
        subprocess.run([sys.executable, REPO / "tools/background.py", root / "Dorbit.exe",
                        "-unattended", "-DeterministicAudio" if offline_audio else "-NoSound",
                        "-NoSplash", "-NoCrashDialog", "-RenderOffscreen", *args, f"-abslog={log}"],
                       cwd=root, check=True, timeout=600)
        if not log.is_file() or not log.stat().st_size:
            raise OSError(f"Missing or empty game log: {log}")
    except (OSError, subprocess.SubprocessError):
        diagnose_startup(root, log)
        raise
    return checked_log(log)


def check_package_flights(root, output, profile, issued, endpoint):
    if issued:
        log = package_job(root, output, "PackagedIssued", *issued_args(endpoint, issued, profile),
                          offline_audio=issued == "accepted")
        check_issued_log(log, issued)
        return

    captures = profile / "Saved" if profile else root / "Dorbit/Saved"
    user_dir = [f"-UserDir={profile}"] if profile else []

    def launch(mode, *extra):
        name = "PackagedFlight" if mode == "DorbitSmoke" else mode
        return package_job(root, output, name, "-" + mode, "-windowed", *FULL_HD,
                           "-UseFixedTimeStep", "-FPS=60", *user_dir, *extra)

    started = time.time()
    check_flight(launch("DorbitSmoke"), captures, started, output if profile else None)
    check_journey(launch, captures, output)
    check_crew(launch, captures, output)
    # Keep the new-pilot tutorial and the one-shot assault isolated from
    # each other and from both of the returning pilots above.
    started = time.time()
    check_menu_result(launch("DorbitMenu", f"-DorbitJourneyId={time.time_ns()}"), captures, started, output)
    started = time.time()
    check_outpost_result(launch("DorbitOutpost", "-DorbitCrew", f"-DorbitJourneyId={time.time_ns()}"),
                         captures, started, output)


PAIR_NETWORK = {"baseline": (0, 0, 0), "impaired": (120, 30, 37)}


def pair_command(endpoint, session, wingman, testing, pilots=2, network=None):
    name = "Wingman" if wingman else "Player"
    args = [WINDOWS / GAME_EXE, "Dorbit", "-NoSplash", "-Multiprocess",
            f"-FlightServer={endpoint}", f"-UserDir={(session if testing else SAVED / 'LocalPair') / name}", f"-abslog={session / (name + '.log')}"]
    if testing or wingman:
        args = [sys.executable, REPO / "tools/background.py", *args, "-unattended", "-NoSound", "-NoCrashDialog"]
    if testing:
        args.append("-DorbitPairTest")
        if network:
            lag, jitter, stall = PAIR_NETWORK[network]
            args.extend(["-DorbitNetStats", f"-DorbitNetLag={lag}", f"-DorbitNetJitter={jitter}",
                         f"-DorbitNetStall={stall}"])
        if pilots == 10:
            args.append("-DorbitTenPilots")
    if wingman:
        return [*args, "-DorbitWingman", "-nullrhi", PAIR_LIMIT + "30", "-ForceLogFlush"]
    if testing:
        args.extend(["-RenderOffscreen", "-windowed", f"-PairCapture={session / 'Formation.png'}"])
    else:
        args.append("-fullscreen")
    return [*args, *FULL_HD, PAIR_GRAPHICS, PAIR_LIMIT + "60"]


def stop_client(process):
    if process.poll() is None:
        process.terminate()
        process.wait(timeout=10)


def fly_pair(endpoint, testing, pilots=2, network=None):
    if network and (not testing or not re.fullmatch(r"127\.0\.0\.1:[0-9]{1,5}", endpoint)
                    or not 1 <= int(endpoint.split(":")[1]) <= 65535):
        raise ValueError("Network profiles require a loopback check-pair endpoint")
    require_package()
    session = SAVED / f"Pair-{time.time_ns()}"
    session.mkdir(parents=True)
    print("Starting the headless wingman. Logs in", session, flush=True)
    started = time.time()
    # Both pair tasks always use separate disposable/private keys.
    pair_env = os.environ.copy()
    pair_env.pop("DORBIT_PILOT_FILE", None)
    # The private desktop wrapper owns the wingman's process tree, even if the player crashes.
    wingman = subprocess.Popen(pair_command(endpoint, session, True, testing, pilots, network),
                               cwd=WINDOWS, env=pair_env, stdout=subprocess.DEVNULL)
    traffic = set()
    log = session / "Wingman.log"
    startup_log = log
    try:
        deadline = time.monotonic() + 90
        while not log.exists() or "Joined as pilot" not in log.read_text(encoding="utf-8-sig", errors="replace"):
            if wingman.poll() is not None or time.monotonic() >= deadline:
                diagnose_startup(WINDOWS, log)
                sys.exit(f"Wingman could not connect to {endpoint}. See {log}")
            time.sleep(.25)
        print("Wingman connected. Starting player.", flush=True)
        startup_log = session / "Player.log"
        command = pair_command(endpoint, session, False, testing, pilots, network)
        if testing and pilots == 10:
            player = subprocess.Popen(command, cwd=WINDOWS, env=pair_env, stdout=subprocess.DEVNULL)
            try:
                # The two original seats must survive the intentional reconnect.
                # Only add traffic once the player has photographed the wingman.
                deadline = time.monotonic() + 480
                while not (session / "Formation.png").is_file():
                    if player.poll() is not None or wingman.poll() is not None or time.monotonic() >= deadline:
                        raise RuntimeError(f"Missing formation before ten-pilot run. See {session}")
                    time.sleep(.1)
                traffic = flight_wire.fly_traffic(endpoint, player, deadline)
            finally:
                stop_client(player)
        else:
            subprocess.run(command, cwd=WINDOWS, env=pair_env, check=True, timeout=480 if testing else None,
                           stdout=subprocess.DEVNULL)
        if not testing:
            return
        if wingman.wait(timeout=60):
            sys.exit(f"Wingman failed. See {log}")
    except (OSError, subprocess.SubprocessError, RuntimeError):
        diagnose_startup(WINDOWS, startup_log)
        raise
    finally:
        stop_client(wingman)

    check_pair_logs(session, started, pilots, traffic, network)


def check_network_log(content, pilot, role, network):
    lag, jitter, stall = PAIR_NETWORK[network]
    metrics = re.search(
        rf"DORBIT_NETWORK pilot={pilot} lag={lag} jitter={jitter} stall={stall} snapshots=(\d+) acks=(\d+) "
        r"mean_ack_ms=(\d+\.\d+) max_jitter_ms=(\d+\.\d+) peak_pending=(\d+) max_correction_m=(\d+\.\d+) "
        r"snaps=(\d+) remote_samples=(\d+) max_gap_m=(\d+\.\d+) stalls_up=(\d+) stalls_down=(\d+)\b", content)
    if not metrics or content.count("DORBIT_NETWORK ") != 1:
        raise RuntimeError(f"Missing or ambiguous {network} network metrics for {role}")
    frames, acks, ack_ms, jitter_ms, pending, correction, snaps, remote, gap, up, down = map(float, metrics.groups())
    if not (frames >= 100 and 40 <= acks <= frames and 0 < pending < 120 and snaps <= frames and
            0 <= ack_ms <= 2000 and 0 <= jitter_ms <= 15000 and math.isfinite(correction + gap)):
        raise RuntimeError(f"Incomplete or invalid network measurements for {role}")
    if (role == "Player" and not remote) or (role == "Wingman" and (remote or gap)):
        raise RuntimeError(f"Invalid interpolation sample count for {role}")
    if (stall and (not up or not down or ack_ms < lag - jitter or jitter_ms < 25 or not pending)
            or not stall and (up or down)):
        raise RuntimeError(f"Network measurements do not reflect the {network} profile for {role}")
    print(role, metrics[0])


def check_pair_logs(session, started, pilots, traffic, network=None):
    ids = set(traffic)
    for role in ("Player", "Wingman"):
        log = session / f"{role}.log"
        content = checked_log(log)
        expected_joins = 2 if role == "Player" else 1
        if "Unexpected pair disconnect" in content or content.count("Joined as pilot") != expected_joins:
            raise RuntimeError(f"Unexpected pair connection history in {log}")
        result = re.search(rf"DORBIT_PAIR_OK pilot=(\d+) pilots={pilots}\b", content)
        if not result:
            raise RuntimeError(f"No {pilots}-pilot movement confirmation in {log}")
        if not re.search(rf"DORBIT_HUNT_OK pilot={result[1]} share=750 shots=\d+ rounds=\d+ pilots={pilots} remote_pulse=1 remote_rocket=1\b", content):
            raise RuntimeError(f"No cooperative kill confirmation in {log}")
        if network:
            check_network_log(content, result[1], role, network)
        ids.add(int(result[1]))
        if role == "Player":
            if not re.search(rf"DORBIT_RETURN_OK pilot={result[1]}\b", content):
                raise RuntimeError(f"No authoritative autopilot arrival in {log}")
            timing = re.search(r"DORBIT_PAIR_FPS [\d.]+ frames=[1-9]\d* mean_ms=[\d.]+ p95_ms=[\d.]+ "
                               r"p99_ms=[\d.]+ worst_ms=[\d.]+ hitches_gt50ms=\d+", content)
            if not timing:
                raise RuntimeError(f"No player frame timings in {log}")
            print(timing[0])
    check_capture(session / "Formation.png", started)
    if len(ids) != pilots:
        raise RuntimeError(f"Expected {pilots} distinct pilot IDs, got {len(ids)}")
    if traffic:
        print("Traffic pilots moved at least 15 m each during combat", *sorted(traffic))
    print("Both clients observed the hunt and the player returned to station", *sorted(ids - traffic))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("task", choices=["export", "build", "sign", "prepare", "check", "play", "sign-package",
                                          "package", "check-package", "server", "server-map", "check-pair", "play-pair"])
    parser.add_argument("--full", action="store_true", help="Force a full Unreal import with prepare")
    parser.add_argument("--zig", help="Path to Zig for a static Linux x86-64 server build")
    parser.add_argument("--endpoint", default="127.0.0.1:7777", help="IPv4:port for pairs, --issued or --session")
    parser.add_argument("--installed", type=Path, metavar="DIRECTORY",
                        help="Check an unchanged Windows package in place (absolute path, check-package only)")
    parser.add_argument("--pilots", type=int, choices=(2, 10), help="Pilots for check-pair (default 2)")
    parser.add_argument("--network", choices=PAIR_NETWORK, help="Measure the two check-pair clients on loopback")
    parser.add_argument("--certificate", help="Signing certificate thumbprint for sign or sign-package")
    parser.add_argument("--small", action="store_true", help="Play at 1152 x 648")
    parser.add_argument("--hud-variant", choices=HUD_VARIANTS, help="Extra flight HUD capture profile or motion at 30 Hz")
    parser.add_argument("--views", metavar="NUMBERS", help="Limit check --catalog to numbered views, such as 5,175-190")
    checks = parser.add_mutually_exclusive_group()
    checks.add_argument("--logic", action="store_true", help="Run portable C++ rules without Unreal")
    checks.add_argument("--headless", action="store_true", help="Run only the NullRHI automation suite")
    checks.add_argument("--preview", action="store_true", help="Preview the main station pages at 720p")
    checks.add_argument("--menu-pages", choices=PREVIEW_PAGES, nargs="+", help="Preview selected pages together")
    checks.add_argument("--boss-motion", action="store_true", help="Record a staged Harbinger battle with check-package")
    checks.add_argument("--motion", action="store_true", help="Capture ten seconds of the 1080p hunt at 30 Hz")
    checks.add_argument("--salvo-motion", action="store_true", help="Capture two overlapping launches in the gallery")
    checks.add_argument("--blast-motion", action="store_true", help="Stage damage, overlapping kills and the Harbinger barrier at 30 Hz")
    checks.add_argument("--salvo-side", action="store_true", help="Repeat the two launches above the Scout patrol")
    checks.add_argument("--hud-gallery", action="store_true", help="Run cockpit tests and capture the flight HUD")
    checks.add_argument("--catalog", action="store_true", help="Capture fleet, contact and sector review stills")
    checks.add_argument("--sector-motion", action="store_true", help="Stage two moving chase views of M2-M5 and each arena")
    checks.add_argument("--haven-motion", action="store_true", help="Stage a Havenframe bay launch and HUD return")
    checks.add_argument("--contact-motion", action="store_true", help="Capture live Skirmisher and Shardling combat")
    checks.add_argument("--banking", action="store_true", help="Sample both banks at full boost with laser fire for every hull")
    checks.add_argument("--fleet-motion", action="store_true", help="Capture a 1080p flight clip of each player hull")
    checks.add_argument("--journey", action="store_true", help="Check guest restart and gate travel in the editor")
    checks.add_argument("--route-motion", action="store_true", help="Run the journey with five 30 Hz arrival clips")
    checks.add_argument("--outpost", action="store_true", help="Check engineering, utility controls and a live assault")
    checks.add_argument("--departure-motion", action="store_true", help="Record a launch and live hunt with check-package")
    checks.add_argument("--approach-motion", action="store_true", help="Record two autopilot approaches with check-package")
    checks.add_argument("--preferences", action="store_true", help="Verify packaged settings and remapped flight after restart")
    checks.add_argument("--services", action="store_true", help="Check cooked service pointer controls at 1080p and 720p")
    checks.add_argument("--campaign-cockpit", action="store_true", help="Check campaign HUD, journal and saved endings")
    checks.add_argument("--campaign", action="store_true", help="Run both 64-mission campaign paths with check-package")
    checks.add_argument("--crew", action="store_true", help="Check hunts, campaign, Roll Call and escort in the editor")
    checks.add_argument("--menu-page", choices=STATION_PAGES, help="Render one console page at 1080p and 720p")
    checks.add_argument("--menu-gallery", action="store_true", help="Capture the isolated station console at three sizes")
    checks.add_argument("--menu", action="store_true", help="Check launch, connection settings and guest resume")
    checks.add_argument("--issued", choices=("accepted", "rejected"),
                        help="Check a disposable loopback issued pilot with check or check-package")
    checks.add_argument("--session", choices=("accepted", "rejected", "lost", "trade", "rejoin"),
                        help="Check guest resume through the native menu with a disposable loopback issued pilot")
    args = parser.parse_args()
    if args.full and args.task != "prepare":
        parser.error("--full is only available for prepare")
    task = args.task
    if args.hud_variant and not args.hud_gallery:
        parser.error("--hud-variant requires check --hud-gallery")
    if args.views and not args.catalog:
        parser.error("--views is only available with check --catalog")
    if args.preferences:
        if task != "check-package" or args.installed is not None or args.pilots is not None or args.network:
            parser.error("Use check-package --preferences without --installed, --network or --pilots")
        check_preferences()
        return
    if args.campaign_cockpit:
        if task != "check-package" or args.installed is not None or args.pilots is not None or args.network:
            parser.error("Use check-package --campaign-cockpit without --installed, --network or --pilots")
        check_campaign_cockpit()
        return
    if args.services:
        if task != "check-package" or args.installed is not None or args.pilots is not None or args.network:
            parser.error("Use check-package --services without --installed, --network or --pilots")
        check_services()
        return
    if args.network and task != "check-pair":
        parser.error("--network is only available for check-pair")
    if args.campaign or args.approach_motion or args.departure_motion:
        if task != "check-package" or args.installed is not None or args.pilots is not None:
            parser.error("Use check-package without --installed or --pilots for campaign or approach recordings")
        if args.departure_motion:
            check_departure()
        elif args.campaign:
            check_campaign()
        else:
            check_approach_motion()
        return
    if args.installed is not None and task != "check-package":
        parser.error("--installed is only available for check-package")
    if args.issued and task not in ("check", "check-package"):
        parser.error("--issued is only available for check or check-package")
    if task != "check" and (args.journey or args.route_motion or args.outpost or args.crew or args.menu or args.menu_gallery or args.menu_page or
                            args.session or args.motion or args.catalog or args.hud_gallery or args.sector_motion or args.fleet_motion or
                            args.haven_motion or args.contact_motion or args.banking or args.blast_motion or
                            args.salvo_motion or args.salvo_side):
        parser.error("--journey, --route-motion, --outpost, --crew, --menu, --menu-gallery, --motion, --salvo-motion, --salvo-side, --fleet-motion, "
                     "--banking, --contact-motion, --haven-motion, --sector-motion, --blast-motion, --catalog, --hud-gallery and --session "
                     "are only available for check")
    if args.pilots is not None and task != "check-pair":
        parser.error("--pilots is only available for check-pair")
    if args.logic or args.headless or args.preview or args.menu_pages:
        if task != "check":
            parser.error("Use these modes with check alone")
        if args.logic:
            return quick_checks.logic()
        if args.headless:
            return check_headless(engine_dir())
        pages = args.menu_pages or PREVIEW_PAGES[:4]
        if len(set(pages)) != len(pages):
            parser.error("Select each menu page once")
        return check_preview(engine_dir(), pages)
    if args.boss_motion:
        if task != "check-package" or args.installed is not None:
            parser.error("Use check-package without --installed for boss recordings")
        check_boss_motion()
        return
    if task == "server":
        build_server(args.zig)
        return
    if task in ("check-pair", "play-pair"):
        fly_pair(args.endpoint, testing=task == "check-pair", pilots=args.pilots or 2, network=args.network)
        return
    if task == "server-map":
        server_map()
        return
    if task == "check-package":
        check_package(args.installed, args.issued, args.endpoint)
        return
    if task == "sign":
        sign_modules(args.certificate)
        return
    if task == "sign-package":
        sign_package(args.certificate)
        return
    if task == "export":
        export()
        return
    engine = engine_dir()
    if args.hud_gallery:
        check_hud_gallery(engine, args.hud_variant)
        return
    if task == "prepare":
        prepare(engine, full=args.full)
        return
    if args.catalog:
        check_catalog(engine, args.views)
        return
    if args.sector_motion:
        check_sector_motion(engine)
        return
    if args.haven_motion:
        check_haven_motion(engine)
        return
    if args.contact_motion:
        check_contact_motion(engine)
        return
    if args.banking:
        check_banking(engine)
        return
    if args.fleet_motion:
        check_fleet_motion(engine)
        return
    if args.motion or args.salvo_motion or args.salvo_side or args.blast_motion:
        check_motion(engine, args.salvo_motion or args.salvo_side, args.salvo_side, args.blast_motion)
        return
    if args.menu_gallery or args.menu_page:
        check_menu_gallery(engine, args.menu_page)
        return
    if args.menu:
        check_menu(engine)
        return
    if args.issued:
        check_issued(engine, args.endpoint, args.issued)
        return
    if args.session:
        check_session(engine, args.endpoint, args.session)
        return
    if args.outpost:
        check_outpost(engine)
        return
    if args.journey or args.crew or args.route_motion:
        check_editor_journey(engine, args.crew, args.route_motion)
        return
    if task == "play":
        require_assets()
        display = ("-windowed", "-ResX=1152", "-ResY=648") if args.small else ("-fullscreen", *FULL_HD)
        run(engine / "Binaries/Win64/UnrealEditor.exe", GAME, "-game", *display, "-NoSplash", timeout=None)
    else:
        {"build": build, "check": check, "package": package}[task](engine)


if __name__ == "__main__":
    main()
