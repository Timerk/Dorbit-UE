"""Offline rehearsal only. Read copied Godot ledgers and stage anonymous UE profiles."""
import argparse
from decimal import Decimal
import hashlib
import json
import math
import os
from pathlib import Path
import re
import subprocess
import tempfile


LIMIT = 2_000_000_000
UTC = 2**32 - 1
SEQUENCE = 2**53 - 1
JOURNAL_BYTES = 1_048_576
GATES = {"vashar": 8, "korrath": 10, "sylith": 12}
SIGNALS = ("available", "active", "done")
# Godot offer order and research fallback for contracts accepted before research.
HUNTS = {"scout": 1, "sentinel": 2, "heavy": 4, "skirmisher": 2, "raider": 3,
         "marauder": 3, "warden": 4, "ravager": 4, "overlord": 5, "needle": 5,
         "grafter": 5, "custodian": 6}
AMMO = "x1 x2 x3 x4 r-310 plt-2026 plt-2021 plt-3030 eco-10 hstrm-01".split()
RESOURCES = "prometium endurium terbium prometid duranium xenomit promerium seprom".split()
MODULES = ("basic solar storage transport prometiumCollector enduriumCollector terbiumCollector "
           "prometidRefinery duraniumRefinery promeriumRefinery xeno sepromRefinery").split()
SKILLS = ("reinforced_plating shield_capacitors field_repairs shield_harmonics composite_armor "
          "cargo_compression salvage_drones bounty_claims xeno_targeting guidance_systems warhead_tuning").split()
BOOSTS = {"lasers": ("prometid", "promerium", "seprom"), "rockets": ("prometid", "promerium", "seprom"),
          "shields": ("duranium", "promerium", "seprom"), "engines": ("duranium", "promerium")}
ID = re.compile(r"[a-z0-9_-]{1,32}")
SPECIALIZATIONS = ("Power", "Hunter", "Capacity", "Recovery", "Cruise", "Sprint")
SUPPLY_CONTROLLERS = ("ammo-cpu", "generator-cpu")


class Refused(ValueError):
    """Only fixed labels and anonymous ordinals may appear in diagnostics."""


def require(ok, reason):
    if not ok:
        raise Refused(reason)


def number(value, high=LIMIT, low=0):
    require(type(value) in (int, Decimal) and low <= value <= high, "number outside supported range")
    return value


def whole(value, high=LIMIT, low=0):
    require(number(value, high, low) == int(value), "fractional integer field")
    return int(value)


def fields(obj, required, label, optional=()):
    require(isinstance(obj, dict), f"invalid {label}")
    if label in ("ledger", "pilot", "equipment") and ("joining" in obj or "still_joining" in obj):
        raise Refused("unsupported joining state")
    require(set(required) <= obj.keys() <= set(required).union(optional),
            f"missing or unsupported {label} fields")
    return obj


def identifier(value):
    require(isinstance(value, str) and ID.fullmatch(value), "invalid identifier")
    return value


def unique(pairs):
    result = dict(pairs)
    require(len(result) == len(pairs), "duplicate JSON key")
    return result


def parse(text):
    try:
        return json.loads(text, object_pairs_hook=unique, parse_float=Decimal,
                          parse_constant=lambda _: require(False, "non-finite number"))
    except Refused:
        raise
    except (ValueError, ArithmeticError, RecursionError):
        raise Refused("malformed JSON") from None


def ammo(value):
    fields(value, AMMO, "ammunition")
    return [whole(value[key]) for key in AMMO]


def boosts(value, ships):
    fields(value, ships, "boost holds")
    result = {}
    for ship, hold in value.items():
        fields(hold, (), "boost group", BOOSTS)
        groups = []
        for group, allowed in BOOSTS.items():
            if group not in hold:
                groups.extend((0, 0, 0))
                continue
            entry = fields(hold[group], ("resource", "remaining"), "reserve")
            resource = entry["resource"]
            require(resource in allowed, "incompatible boost")
            amount = number(entry["remaining"])
            require(amount > 0, "empty boost")
            if group in ("lasers", "rockets"):
                seconds, elapsed = whole(amount), 0
            else:
                # A partially used final tick is still active, as in Godot.
                ticks = max(1, math.ceil(amount * 60))
                seconds, elapsed = (ticks + 59) // 60, (-ticks) % 60
            groups.extend((RESOURCES.index(resource), seconds, elapsed))
        result[ship] = groups
    return result


def metadata(obj):
    fields(obj, ("id", "sequence"), "combat journal metadata")
    require(isinstance(obj["id"], str) and re.fullmatch("[0-9a-f]{32}", obj["id"]), "bad journal ID")
    return whole(obj["sequence"], SEQUENCE)


def replay(text, snapshot, pilots):
    checkpoint = metadata(snapshot)
    require(text.endswith("\n"), "interrupted combat journal")
    header, *records = text[:-1].split("\n")
    base = parse(header)
    sequence = metadata(base)
    require(base["id"] == snapshot["id"] and sequence <= checkpoint, "mismatched journal header")
    for line in records:
        pair = parse(line)
        require(isinstance(pair, list) and len(pair) == 2 and isinstance(pair[0], str) and
                hashlib.sha256(pair[0].encode()).hexdigest() == pair[1], "combat journal checksum")
        body = fields(parse(pair[0]), ("sequence", "ammo", "boosts"), "combat transaction")
        sequence += 1
        require(whole(body["sequence"], SEQUENCE, 1) == sequence, "combat journal sequence gap or repeat")
        require(body["ammo"] or body["boosts"], "empty combat transaction")
        for key in ("ammo", "boosts"):
            updates = fields(body[key], (), "journal pilot", pilots)
            for pilot, update in updates.items():
                target = pilots[pilot]
                if key == "ammo":
                    ammo(update)
                else:
                    ships = target["equipment"]["ships"]
                    if sequence <= checkpoint:
                        # A later purchase can add a hull before compaction.
                        require(isinstance(update, dict) and update and update.keys() <= ships.keys(),
                                "invalid checkpointed boost holds")
                        ships = update.keys()
                    boosts(update, ships)
                if sequence > checkpoint:
                    target[key] = update  # Absolute replacement, never an additive reward.
    require(sequence >= checkpoint, "journal ends before checkpoint")
    return sequence - checkpoint


def starter():
    items = {model: {"model": model, "ship": "starter", "slot": slot}
             for model, slot in (("laser", "laser1"), ("shield", "generator1"), ("engine", "generator2"))}
    return {"revision": 0, "active_ship": "starter", "ships": {"starter": "pathfinder"}, "items": items}


def normalize(pilot, version, runs):
    """Apply PilotStore.load_ledger defaults only where that schema omitted a feature."""
    fields(pilot, ("credits", "verifier"), "pilot",
           "equipment ammo boosts cargo contracts contract premium skylab uridium".split())
    verifier = pilot.pop("verifier")
    require(isinstance(verifier, str) and re.fullmatch("[0-9a-f]{64}", verifier), "invalid pilot metadata")
    pilot["credits"] = whole(pilot["credits"])
    if "contract" in pilot:
        require("contracts" not in pilot, "conflicting hunt ledgers")
        legacy = pilot.pop("contract")
        require(isinstance(legacy, dict), "invalid legacy contract")
        pilot["contracts"] = {identifier(legacy.get("type")): legacy} if legacy else {}
    contracts = fields(pilot.setdefault("contracts", {}), (), "hunt board", HUNTS)
    require(len(contracts) <= 3, "too many hunts")
    for kind, hunt in contracts.items():
        fields(hunt, ("run", "type", "progress", "required", "reward"), "hunt", ("research",))
        require(hunt["type"] == kind, "mismatched hunt type")
        run = hunt.pop("run")
        require(isinstance(run, str) and re.fullmatch("[0-9a-f]{64}", run), "invalid hunt run ID")
        require(run not in runs, "duplicate hunt run ID")
        runs.add(run)
    require(("equipment" in pilot) == (version >= 2), "equipment schema mismatch")
    if version == 1:
        pilot["equipment"] = starter()
    gear = fields(pilot["equipment"], ("revision", "active_ship", "ships", "items"), "equipment",
                  ("research", "story", "side_quests", "gates", "expedition"))
    ships = gear["ships"]
    require(isinstance(ships, dict) and identifier(gear["active_ship"]) in ships, "invalid active ship")
    for ship, model in ships.items():
        identifier(ship)
        identifier(model)
    require(("cargo" in pilot) == (version >= 3), "cargo schema mismatch")
    if version < 3:
        pilot["cargo"] = {ship: {} for ship in ships}
    require(version >= 4 or "ammo" not in pilot, "unexpected ammunition")
    require(version != 4 or "ammo" in pilot or "boosts" in pilot, "incomplete schema 4")
    if version < 5 and "ammo" not in pilot:
        pilot["ammo"] = {"x1": 10000, "x2": 0, "x3": 0, "x4": 0}
    if version < 7 and isinstance(pilot.get("ammo"), dict) and set(pilot["ammo"]) == set(AMMO[:4]):
        pilot["ammo"].update(dict.fromkeys(AMMO[4:], 0))
        pilot["ammo"]["r-310"] = 100
    if version < 6 and "boosts" not in pilot:
        pilot["boosts"] = {ship: {} for ship in ships}
    ammo(pilot.get("ammo"))
    boosts(pilot.get("boosts"), ships)
    if "skylab" not in pilot:
        require(version < 7 and "premium" not in pilot and "uridium" not in pilot, "missing Foundry")
    else:
        require(type(pilot.get("premium")) is bool, "missing or invalid premium flag")
        require(("uridium" in pilot) == (version < 6), "industry wallet schema mismatch")
        if version < 6:
            pilot["credits"] = whole(pilot["credits"] + 100 * whole(pilot.pop("uridium")))


def read_copy(source, kind):
    for suffix in (".lock", ".tmp", ".combat.tmp", ".bak.tmp"):
        require(not os.path.lexists(source / ("pilots.json" + suffix)), "lock or interrupted save present")
    path = source / "pilots.json"
    journal = source / "pilots.json.combat"
    require(path.is_file() and not path.is_symlink(), "missing or linked snapshot")
    data = fields(parse(path.read_bytes().decode()), ("version", "pilots"), "ledger", ("combat_journal",))
    version = whole(data["version"], 8, 1)
    pilots = data["pilots"]
    require(isinstance(pilots, dict) and pilots, "empty ledger")
    if kind == "guest":
        require(set(pilots) == {"guest"}, "expected one offline guest")
    paired = kind == "server" and version == 8
    require(("combat_journal" in data) == paired and os.path.lexists(journal) == paired,
            "missing or unexpected combat journal")
    runs = set()
    for index, key in enumerate(sorted(pilots), 1):
        try:
            normalize(pilots[identifier(key)], version, runs)
        except Refused as exc:
            raise Refused(f"pilot {index}: {exc}") from None
    applied = 0
    if paired:
        require(journal.is_file() and not journal.is_symlink(), "invalid combat journal file")
        with journal.open("rb") as stream:
            raw = stream.read(JOURNAL_BYTES + 1)
        require(len(raw) <= JOURNAL_BYTES, "oversized combat journal")
        applied = replay(raw.decode(), data["combat_journal"], pilots)
    return version, [pilots[key] for key in sorted(pilots)], applied


def quantities(values):
    fields(values, (), "cargo or manifest", RESOURCES)
    return [whole(values[key], LIMIT, 1) if key in values else 0 for key in RESOURCES]


def industry(lab, ships, legacy):
    fields(lab, ("version", "balance_version", "lastSimulatedAt", "fair_turn", "inventory", "modules",
                 "carry", "robots", "shipment", "last_outputs", "last_net"), "Foundry")
    require(whole(lab["version"]) == whole(lab["balance_version"]) == 1, "unsupported Foundry balance")
    for key in ("inventory", "last_net"):
        fields(lab[key], RESOURCES, key)
    for key in ("modules", "carry", "last_outputs"):
        fields(lab[key], MODULES, key)
    for net in lab["last_net"].values():
        whole(net, LIMIT, -LIMIT)
    yield ("foundry", whole(lab["lastSimulatedAt"], UTC), whole(lab["fair_turn"], 1),
           *(whole(lab["inventory"][key]) for key in RESOURCES))
    for key in MODULES:
        whole(lab["last_outputs"][key])
        module = fields(lab["modules"][key], ("level", "enabled", "upgrade"), "module")
        level = whole(module["level"], 20)
        require(type(module["enabled"]) is bool, "module power flag")
        carry = round(number(lab["carry"][key]) * 36000)
        start = finish = 0
        if module["upgrade"] is not None:
            job = fields(module["upgrade"], ("targetLevel", "startedAt", "finishesAt"), "upgrade")
            require(whole(job["targetLevel"], 20) == level + 1 and key != "transport", "upgrade target")
            start = whole(job["startedAt"], UTC)
            finish = whole(job["finishesAt"], UTC, start + 1)
        yield "module", level, int(module["enabled"]), carry, start, finish
    advanced = "uridium" if legacy else "advanced"
    fields(lab["robots"], MODULES[4:7], "collector queues")
    for key in MODULES[4:7]:
        queue = fields(lab["robots"][key], ("credit", advanced, "active"), "robots")
        active = queue["active"]
        require(isinstance(active, list) and len(active) <= 12, "collector slots")
        slots = []
        for robot in active:
            fields(robot, ("kind", "startedAt", "expiresAt"), "robot")
            start = whole(robot["startedAt"], UTC)
            require(robot["kind"] in ("credit", advanced) and
                    whole(robot["expiresAt"], UTC + 172800) == start + 172800, "robot type or expiry")
            slots.extend((start, int(robot["kind"] == advanced)))
        yield "robots", whole(queue["credit"]), whole(queue[advanced]), len(active), *slots
    shipment = lab["shipment"]
    if shipment is None:
        yield "shipment", 0
        return
    fields(shipment, ("id", "recipientId", "dispatchedAt", "arrivesAt", "manifest", "delivered"), "shipment")
    match = re.fullmatch(r"shipment-([1-9][0-9]{0,9})", identifier(shipment["id"]))
    recipient = identifier(shipment["recipientId"])
    require(match and shipment["delivered"] is False and recipient in ships and shipment["manifest"],
            "invalid shipment ID, recipient or delivery state")
    yield ("shipment", whole(int(match[1])), ships[recipient], whole(shipment["dispatchedAt"], UTC),
           whole(shipment["arrivesAt"], UTC), *quantities(shipment["manifest"]))


def expedition(gear):
    if "expedition" not in gear:
        return ("expedition",) + (0,) * 13
    state = fields(gear["expedition"], ("signals", "archive", "intel", "routes", "repairs"),
                   "expedition", ("memories",))
    memories = whole(state.get("memories", 0), 31)
    signals = whole(state["signals"], 0xfffff)
    archive = whole(state["archive"], 0xfffff)
    require(not archive & ~signals and whole(state["intel"], 20) == archive.bit_count(),
            "inconsistent expedition archive or intel")
    routes, repairs = state["routes"], state["repairs"]
    require(isinstance(routes, list) and isinstance(repairs, list) and
            len(routes) == len(repairs) and len(routes) in (4, 5), "invalid expedition counters")
    # Godot appends the M5 slot only after its first circuit leg or repair.
    # A pilot can already have M5 archive bits with only four counters.
    legs = [whole(n) for n in routes] + [0] * (5 - len(routes))
    fixes = [whole(n) for n in repairs] + [0] * (5 - len(repairs))
    for i, count in enumerate(legs):
        require(not count or (archive >> (4 * i)) & 15 == 15, "route without completed survey")
    return "expedition", signals, archive, *legs, *fixes, memories


def progress(gear):
    gates = gear.get("gates", {})
    if isinstance(gates, dict) and "parts" in gates:
        gates = {"vashar": gates}
    fields(gates, (), "gates", GATES)
    for key, required in GATES.items():
        gate = gates.get(key, {"signal": "available", "parts": 0, "progress": 0})
        fields(gate, ("signal", "parts", "progress"), "gate")
        signal = gate["signal"]
        require(signal in SIGNALS, "invalid gate signal")
        yield ("gate", key, whole(gate["parts"], 999), SIGNALS.index(signal),
               whole(gate["progress"], required - 1 if signal == "active" else 0))
    yield expedition(gear)

    research = gear.get("research", {"points": 0, "resets": 0, "skills": {}})
    fields(research, ("points", "resets", "skills"), "research")
    skills = fields(research["skills"], (), "skill", SKILLS)
    yield ("research", whole(research["points"], 1_000_000), whole(research["resets"], 64),
           *(whole(skills[k], 5, 1) if k in skills else 0 for k in SKILLS))

    story = gear.get("story", {"step": 0, "progress": 0})
    fields(story, ("step", "progress"), "story", ("channel",))
    step = whole(story["step"], 64)
    require(("channel" in story) == (step == 64) and story.get("channel", "private") in ("public", "private"),
            "invalid campaign ending")
    yield "story", step, whole(story["progress"], 255), (None, "private", "public").index(story.get("channel"))
    jobs = gear.get("side_quests", {"tracked": -1, "steps": [0] * 3, "endings": [0] * 3})
    fields(jobs, ("tracked", "steps", "endings"), "Roll Call")
    for key in ("steps", "endings"):
        require(isinstance(jobs[key], list) and len(jobs[key]) == 3, "invalid Roll Call jobs")
    yield ("jobs", whole(jobs["tracked"], 2, -1), *(whole(n, 5) for n in jobs["steps"]),
           *(whole(n, 2) for n in jobs["endings"]))


def rows(pilot, version, kind):
    gear = pilot["equipment"]
    ships = gear["ships"]
    revision = whole(gear["revision"])
    yield "rehearsal-v21", kind, pilot["credits"], revision, int(pilot.get("premium", False))
    yield "ammo", *ammo(pilot["ammo"])
    yield from progress(gear)
    yield "industry", int("skylab" in pilot)
    if "skylab" in pilot:
        yield from industry(pilot["skylab"], ships, version < 6)
    yield "fleet", ships[gear["active_ship"]], len(ships)
    holds = fields(pilot["cargo"], ships, "cargo holds")
    reserves = boosts(pilot["boosts"], ships)
    for ship, model in ships.items():
        yield "ship", model, *quantities(holds[ship]), *reserves[ship]
    items = gear["items"]
    require(isinstance(items, dict), "invalid item collection")
    yield "items", len(items)
    for key, item in items.items():
        identifier(key)
        fields(item, ("model", "ship", "slot"), "item", ("enabled", "ammo_type", "level", "specialization"))
        model = identifier(item["model"])
        level, path = 0, "-"
        if "level" in item or "specialization" in item:
            # Only pass known tokens. The native catalogue checks the model/path pair.
            path = item.get("specialization")
            require(path in SPECIALIZATIONS, "invalid specialization")
            level = whole(item.get("level"), 10, 1)
        # Extras.enabled defaults Watchdog on and the spending controllers off.
        default_enabled = model not in SUPPLY_CONTROLLERS
        enabled = item.get("enabled", default_enabled)
        if "enabled" in item:
            require((model in SUPPLY_CONTROLLERS or model == "repair-auto") and type(enabled) is bool,
                    "invalid controller setting")
        pulse = 0
        if "ammo_type" in item:
            require(model == "ammo-cpu" and item["ammo_type"] in AMMO[:3], "invalid controller ammunition")
            pulse = AMMO.index(item["ammo_type"])
        ship = item["ship"]
        if ship == "":
            require(item["slot"] == "", "invalid storage slot")
            require(enabled == default_enabled and not pulse, "unsupported stored controller settings")
            location, slot = "-", "-"
        else:
            require(identifier(ship) in ships, "item fitted to missing ship")
            location, slot = ships[ship], identifier(item["slot"])
        yield "item", model, location, slot, int(enabled), level, path, pulse
    yield "hunts", len(pilot["contracts"])
    for key, research in HUNTS.items():
        if key in pilot["contracts"]:
            hunt = pilot["contracts"][key]
            required = whole(hunt["required"], 1000, 1)
            yield ("hunt", key.capitalize(), whole(hunt["progress"], required), required,
                   whole(hunt["reward"], LIMIT, 1), whole(hunt.get("research", research), 1000))
    yield ("end",)


def convert(pilot, version, kind, helper, staging):
    payload = "".join(" ".join(map(str, row)) + "\n" for row in rows(pilot, version, kind))
    result = subprocess.run([helper], cwd=staging, input=payload.encode("ascii"), capture_output=True, timeout=30)
    if result.returncode:
        reason = result.stderr.decode("ascii", "replace").strip()
        raise Refused(reason if result.returncode in (1, 2) and reason else "profile helper failed")
    return staging / "converted.profile"


def rehearse(source, kind, output, helper, verify=False):
    require(kind in ("guest", "server"), "unknown store kind")
    source = source.resolve(strict=True)
    helper = helper.resolve(strict=True)
    require(helper.is_file() and not helper.is_relative_to(source), "use a trusted helper outside the copy")
    require(output.name not in ("", ".", "..") and not output.is_symlink(), "invalid output path")
    output = output.parent.resolve(strict=True) / output.name
    resolved = output.resolve()
    require(not resolved.is_relative_to(source) and not source.is_relative_to(resolved), "overlapping stores")
    require(output.is_dir() if verify else not os.path.lexists(output),
            "verify needs an existing store" if verify else "output exists, use --verify or a fresh destination")
    version, pilots, applied = read_copy(source, kind)
    with tempfile.TemporaryDirectory(dir=output.parent, prefix=".rehearse-") as work:
        staging = Path(work)
        profiles = staging / kind
        profiles.mkdir(mode=0o700)
        for index, pilot in enumerate(pilots, 1):
            try:
                profile = convert(pilot, version, kind, helper, staging)
            except Refused as exc:
                raise Refused(f"pilot {index}: {exc}") from None
            name = "guest.profile" if kind == "guest" else f"pilot-{index:06d}.profile"
            profile.rename(profiles / name)
        target = output / kind
        if verify:
            require(set(output.iterdir()) == {target} and target.is_dir() and not target.is_symlink() and
                    {p.name for p in target.iterdir()} == {p.name for p in profiles.iterdir()},
                    "store contents or kind changed")
            for file in profiles.iterdir():
                saved = target / file.name
                require(saved.is_file() and not saved.is_symlink() and
                        saved.read_bytes() == file.read_bytes(), "profile changed")
        else:
            # Reserve the root exclusively after ALL profiles pass, then publish
            # the entire kind directory in one same-filesystem rename.
            output.mkdir(mode=0o700)
            profiles.rename(target)
    return f"{kind} schema {version}, {len(pilots)} profile(s), {applied} combat record(s) replayed"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--copy", type=Path, required=True, help="private copy directory containing pilots.json")
    parser.add_argument("--kind", choices=("guest", "server"), required=True)
    parser.add_argument("--out", type=Path, required=True, help="new store root outside the input directory")
    parser.add_argument("--helper", type=Path, required=True, help="trusted save_rehearsal executable")
    parser.add_argument("--verify", action="store_true", help="repeat and compare without changing the store")
    args = parser.parse_args()
    try:
        summary = rehearse(args.copy, args.kind, args.out, args.helper, args.verify)
    except Refused as exc:
        parser.exit(1, f"Refused: {exc}\n")
    except (OSError, UnicodeError, ArithmeticError, subprocess.SubprocessError, RuntimeError):
        parser.exit(1, "Refused: input encoding, path, storage or helper failure\n")
    print("Verified" if args.verify else "Created", summary)


if __name__ == "__main__":
    main()
