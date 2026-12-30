"""Synthetic, disposable Godot ledgers. No network, credentials or installed game."""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from Unreal.Tools import save_rehearsal as save


HEADER = {"id": "a" * 32, "sequence": 4}


def foundry():
    modules = {key: {"enabled": key != "solar", "level": 1, "upgrade": None} for key in save.MODULES}
    modules["basic"]["upgrade"] = {"targetLevel": 2, "startedAt": 199940, "finishesAt": 200060}
    robots = {key: {"active": [], "credit": 0, "advanced": 0} for key in save.MODULES[4:7]}
    queue = robots["prometiumCollector"]
    queue.update(credit=3, advanced=1)
    for i in range(12):
        start = 27230 + i * 100
        queue["active"].append({"kind": "advanced" if i == 1 else "credit",
                                "startedAt": start, "expiresAt": start + 172800})
    return {"version": 1, "balance_version": 1, "lastSimulatedAt": 200000, "fair_turn": 1,
            "inventory": {key: i+15 for i, key in enumerate(save.RESOURCES)},
            "modules": modules, "robots": robots, "carry": dict.fromkeys(save.MODULES, 0) | {"prometiumCollector": 0.5},
            "last_outputs": dict.fromkeys(save.MODULES, 0), "last_net": dict.fromkeys(save.RESOURCES, -1),
            "shipment": {"id": "shipment-81", "dispatchedAt": 199790, "arrivesAt": 200070,
                         "recipientId": "little", "manifest": {"prometium": 140}, "delivered": False}}


def hunt(kind, digit, progress, required, reward, **terms):
    return {"type": kind, "run": digit * 64, "progress": progress,
            "required": required, "reward": reward, **terms}


def returning(channel="public"):
    gear = save.starter()
    gear.update(revision=82, active_ship="large", story={"step": 64, "progress": 0, "channel": channel},
                expedition={"signals": 0xf002f, "archive": 0xf000f, "intel": 8, "memories": 17,
                            "routes": [6, 0, 0, 0, 7], "repairs": [0, 0, 0, 0, 1]},
                side_quests={"tracked": 1, "steps": [2, 3, 4], "endings": [2, 0, 1]},
                gates={"sylith": {"parts": 999, "signal": "available", "progress": 0},
                       "vashar": {"parts": 13, "signal": "active", "progress": 7},
                       "korrath": {"parts": 18, "signal": "done", "progress": 0}},
                research={"points": 27, "resets": 2, "skills": {"reinforced_plating": 5, "shield_capacitors": 3,
                                                              "cargo_compression": 2, "xeno_targeting": 1}})
    gear["ships"].update(large="goliath", little="phoenix")
    for model, slot in (("rep-2", "extra2"), ("repair-auto", "extra3"), ("lf-4", "laser15"),
                        ("fs-01", "generator15"), ("hst-2", "launcher1")):
        gear["items"][model] = {"model": model, "ship": "large", "slot": slot}
    gear["items"]["repair-auto"]["enabled"] = False
    gear["items"]["spare"] = {"model": "laser", "ship": "", "slot": ""}
    gear["items"]["reward"] = {"model": "sg3n-b00", "ship": "", "slot": ""}
    items = gear["items"]
    items["lf-4"].update(level=10, specialization="Hunter")
    items["fs-01"].update(level=3, specialization="Recovery")
    items["laser"].update(level=1, specialization="Power")
    items["engine"].update(level=5, specialization="Sprint")
    items["reward"].update(level=4, specialization="Capacity")
    items["vector"] = dict(model="g3n-7900", ship="", slot="", level=2, specialization="Cruise")
    for key in ("first", "second"):
        items[key] = dict(items["spare"], level=2, specialization="Hunter")
    # Godot tests/extras_test.gd fits a Mender, Watchdog and Stowaway on
    # the starter with Junction. Write expanded occupants before Junction.
    items.update({
        "purchase-1": dict(model="rep-1", ship="starter", slot="extra2"),
        "purchase-2": dict(model="repair-auto", ship="starter", slot="extra3"),
        "purchase-3": dict(model="cargo-expander", ship="starter", slot="extra4"),
        "purchase-4": dict(model="ammo-cpu", ship="large", slot="extra4", enabled=True, ammo_type="x3"),
        "purchase-5": dict(model="generator-cpu", ship="large", slot="extra5", enabled=True),
        "purchase-6": dict(model="cargo-expander", ship="little", slot="extra2"),
        "purchase-7": dict(model="ammo-cpu", ship="little", slot="extra3", enabled=False, ammo_type="x2"),
    })
    for ship in gear["ships"]:
        items["junction-" + ship] = dict(model="slot-cpu-1", ship=ship, slot="extra1")
    for model in ("slot-cpu-1", "cargo-expander", "ammo-cpu", "generator-cpu"):
        items["spare-" + model] = dict(model=model, ship="", slot="")
    return {"verifier": "0"*64, "credits": 7654321, "equipment": gear, "premium": False, "skylab": foundry(),
            "ammo": {key: i+500 for i, key in enumerate(save.AMMO)},
            "cargo": {"starter": {"terbium": 37}, "little": {"prometium": 5},
                      "large": {key: i+10 for i, key in enumerate(save.RESOURCES)}},
            "boosts": {"starter": {"rockets": {"resource": "promerium", "remaining": 7}}, "little": {},
                       "large": {"shields": {"resource": "duranium", "remaining": 20.25},
                                 "lasers": {"resource": "seprom", "remaining": 50}}},
            "contracts": {"grafter": hunt("grafter", "c", 1, 2, 85000),
                          "sentinel": hunt("sentinel", "b", 3, 4, 6700),
                          "raider": hunt("raider", "d", 0, 3, 11000, research=7)}}


def pending():
    gear = save.starter()
    gear.update(revision=3, story={"step": 3, "progress": 1},
                expedition={"signals": 0x80000, "archive": 0x80000, "intel": 1,
                            "routes": [0, 0, 0, 0], "repairs": [1, 0, 0, 0]},
                gates={"parts": 5, "signal": "active", "progress": 2})
    # This pilot stored the starter engine and traded it to the other pilot.
    del gear["items"]["engine"]
    return {"verifier": "1"*64, "credits": save.LIMIT, "equipment": gear, "premium": False,
            "skylab": foundry() | {"shipment": None}, "cargo": {"starter": {}}, "boosts": {"starter": {}},
            "ammo": returning()["ammo"],
            "contracts": {"scout": hunt("scout", "e", 3, 3, 900),
                          "custodian": hunt("custodian", "f", 1, 1, 100000)}}


def entry(sequence, ammo=None, boosts=None):
    text = json.dumps({"ammo": ammo or {}, "boosts": boosts or {}, "sequence": sequence}, separators=(",", ":"))
    return json.dumps([text, hashlib.sha256(text.encode()).hexdigest()]) + "\n"


def journal():
    pilot = returning()
    pilot["boosts"]["large"]["shields"]["remaining"] = 12.25
    pilot["boosts"]["large"]["lasers"]["remaining"] = 42
    return (json.dumps(HEADER | {"sequence": 3}) + "\n" +
            entry(4, {"second": pilot["ammo"] | {"x1": 123}}) +
            entry(5, {"first": pilot["ammo"] | {"x1": 495}}) +
            entry(6, {"first": pilot["ammo"] | {"x1": 492}}, {"first": pilot["boosts"]}))


class Copies(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.source = self.root / "copy"
        self.source.mkdir()
        self.snapshot = self.source / "pilots.json"
        self.combat = self.source / "pilots.json.combat"
        self.output = self.root / "new"

    def write(self, data):
        self.snapshot.write_bytes(json.dumps(data).encode())

    def guest(self, pilot):
        self.write({"version": 8, "pilots": {"guest": pilot}})

    def server(self):
        first = returning("private")
        first["equipment"]["items"]["trade-82-1"] = {"model": "engine", "ship": "", "slot": ""}
        self.write({"version": 8, "pilots": {"second": pending(), "first": first},
                    "combat_journal": HEADER})
        self.combat.write_bytes(journal().replace("\n", "\r\n").encode())

    def contents(self):
        return {f.name: f.read_bytes() for f in self.source.iterdir()}

    def payload(self, kind="guest"):
        version, pilots, _ = save.read_copy(self.source, kind)
        return list(save.rows(pilots[0], version, kind))


class ReaderTest(Copies):
    def test_premium_projection(self):
        pilot = returning()
        pilot["premium"] = True
        self.guest(pilot)
        self.assertEqual(self.payload()[0][-1], 1)
        del pilot["premium"]
        self.guest(pilot)
        with self.assertRaisesRegex(save.Refused, "premium"):
            self.payload()

    def test_guest_projection(self):
        self.guest(returning())
        before = self.contents()
        rows = self.payload()
        self.assertEqual(rows[0], ("rehearsal-v22", "guest", 7654321, 82, 0))
        self.assertIn(("expedition", 0xf002f, 0xf000f, 6, 0, 0, 0, 7, 0, 0, 0, 0, 1, 17), rows)
        self.assertIn(("story", 64, 0, 2), rows)
        self.assertIn(("jobs", 1, 2, 3, 4, 2, 0, 1), rows)
        self.assertIn(("gate", "vashar", 13, 1, 7), rows)
        self.assertIn(("gate", "korrath", 18, 2, 0), rows)
        self.assertIn(("gate", "sylith", 999, 0, 0), rows)
        self.assertIn(("hunts", 3), rows)
        self.assertEqual([row for row in rows if row[0] == "hunt"], [
            ("hunt", "Sentinel", 3, 4, 6700, 2), ("hunt", "Raider", 0, 3, 11000, 7),
            ("hunt", "Grafter", 1, 2, 85000, 5)])
        self.assertIn(("item", "repair-auto", "goliath", "extra3", 0, 0, "-", 0), rows)
        self.assertIn(("item", "repair-auto", "pathfinder", "extra3", 1, 0, "-", 0), rows)
        self.assertIn(("item", "lf-4", "goliath", "laser15", 1, 10, "Hunter", 0), rows)
        self.assertIn(("item", "engine", "pathfinder", "generator2", 1, 5, "Sprint", 0), rows)
        self.assertIn(("item", "laser", "-", "-", 1, 0, "-", 0), rows)
        self.assertEqual(rows.count(("item", "laser", "-", "-", 1, 2, "Hunter", 0)), 2)
        self.assertIn(("item", "slot-cpu-1", "pathfinder", "extra1", 1, 0, "-", 0), rows)
        self.assertIn(("item", "cargo-expander", "phoenix", "extra2", 1, 0, "-", 0), rows)
        self.assertIn(("item", "ammo-cpu", "goliath", "extra4", 1, 0, "-", 2), rows)
        self.assertIn(("item", "generator-cpu", "goliath", "extra5", 1, 0, "-", 0), rows)
        self.assertIn(("item", "ammo-cpu", "phoenix", "extra3", 0, 0, "-", 1), rows)
        for model in ("ammo-cpu", "generator-cpu"):
            self.assertIn(("item", model, "-", "-", 0, 0, "-", 0), rows)
        self.assertIn(("module", 1, 1, 18000, 0, 0), rows)
        self.assertIn(("shipment", 81, "phoenix", 199790, 200070, 140, 0, 0, 0, 0, 0, 0, 0), rows)
        for private in ("0"*64, "b"*64, "c"*64, "d"*64, "large", "little", "starter", "spare"):
            self.assertNotIn(private, str(rows))
        self.assertEqual(self.contents(), before)

    def test_controller_settings_and_storage(self):
        pilot = returning()
        items = pilot["equipment"]["items"]
        items["purchase-4"].pop("ammo_type")
        items["purchase-4"].pop("enabled")
        items["spare-ammo-cpu"].update(enabled=False, ammo_type="x1")
        self.guest(pilot)
        self.assertIn(("item", "ammo-cpu", "goliath", "extra4", 0, 0, "-", 0), self.payload())
        for key, changes in (("purchase-4", dict(ammo_type="x4")), ("purchase-4", dict(ammo_type=None)),
                             ("purchase-4", dict(enabled=1)), ("purchase-5", dict(ammo_type="x1")),
                             ("purchase-3", dict(enabled=True)), ("junction-little", dict(enabled=False)),
                             ("spare-ammo-cpu", dict(ammo_type="x4")), ("spare-generator-cpu", dict(enabled=1)),
                             ("repair-auto", dict(ship="", slot="extra1"))):
            original = items[key]
            items[key] = original | changes
            self.guest(pilot)
            with self.subTest(key=key, changes=changes), self.assertRaises(save.Refused):
                self.payload()
            items[key] = original

    def test_stored_controller_variants(self):
        pilot = returning()
        items = pilot["equipment"]["items"]
        items["spare-ammo-cpu"].update(enabled=True, ammo_type="x3")
        items["spare-generator-cpu"].update(enabled=True)
        items["repair-auto"].update(ship="", slot="")
        self.guest(pilot)
        rows = self.payload()
        for model, enabled, pulse in (("ammo-cpu", 1, 2), ("generator-cpu", 1, 0), ("repair-auto", 0, 0)):
            self.assertIn(("item", model, "-", "-", enabled, 0, "-", pulse), rows)

    def test_invalid_engineering_fields(self):
        for changes in (dict(level=1), dict(specialization="Power"),
                        dict(level=1, specialization="power"), dict(level=1, specialization="Power\nend"),
                        *(dict(level=value, specialization="Hunter") for value in (0, 11, 1.5, True, None))):
            pilot = returning()
            pilot["equipment"]["items"]["spare"].update(changes)
            self.guest(pilot)
            with self.subTest(changes=changes), self.assertRaises(save.Refused):
                self.payload()

    def test_four_counter_and_absent_surveys(self):
        pilot = pending()
        self.guest(pilot)
        self.assertIn(("expedition", 0x80000, 0x80000, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0), self.payload())
        del pilot["equipment"]["expedition"]
        self.guest(pilot)
        self.assertIn(("expedition",) + (0,) * 13, self.payload())

    def test_memories_are_independent_of_archived_sites(self):
        pilot = pending()
        pilot["equipment"]["expedition"]["memories"] = 31
        self.guest(pilot)
        self.assertIn(("expedition", 0x80000, 0x80000, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 31), self.payload())

    def test_bad_surveys(self):
        for changes in (dict(memories=32), dict(memories=-1), dict(memories=True),
                        dict(intel=7), dict(signals=15), dict(signals=1 << 20),
                        dict(routes=[0] * 4), dict(repairs=[0] * 6), dict(routes=[0, 1, 0, 0, 0]),
                        dict(routes=[0] * 3, repairs=[0] * 3), dict(repairs=[0] * 4 + [save.LIMIT + 1]),
                        dict(repairs=[False] * 5), dict(stages=[2] * 5)):
            pilot = returning()
            pilot["equipment"]["expedition"].update(changes)
            self.guest(pilot)
            with self.subTest(changes=changes), self.assertRaises(save.Refused):
                self.payload()

    def test_legacy_hunts_and_gates(self):
        for kind, research in save.HUNTS.items():
            with self.subTest(kind=kind):
                pilot = pending()
                del pilot["contracts"]
                pilot["contract"] = hunt(kind, "a", 9, 10, 110)
                self.guest(pilot)
                rows = self.payload()
                self.assertIn(("hunt", kind.capitalize(), 9, 10, 110, research), rows)
                self.assertIn(("gate", "vashar", 5, 1, 2), rows)
                self.assertIn(("gate", "korrath", 0, 0, 0), rows)
                self.assertIn(("gate", "sylith", 0, 0, 0), rows)

    def test_bad_hunts_and_gates(self):
        for change in (
                lambda p: p.update(contract={}),
                lambda p: p["contracts"].update(heavy=hunt("heavy", "a", 0, 1, 100)),
                lambda p: p.update(contracts={"unknown": hunt("unknown", "a", 0, 1, 100)}),
                lambda p: p["contracts"]["sentinel"].update(type="heavy"),
                lambda p: p["contracts"]["raider"].update(run="b"*64),
                lambda p: p["contracts"]["raider"].update(run="abc"),
                lambda p: p["contracts"]["raider"].update(progress=4),
                lambda p: p["contracts"]["raider"].pop("reward"),
                lambda p: p["contracts"]["raider"].update(research=True),
                lambda p: p["equipment"]["gates"]["vashar"].update(progress=8),
                lambda p: p["equipment"]["gates"]["korrath"].update(progress=1),
                lambda p: p["equipment"]["gates"]["sylith"].update(parts=1000),
                lambda p: p["equipment"]["gates"]["sylith"].update(signal="victory"),
                lambda p: p["equipment"]["gates"]["sylith"].pop("signal"),
                lambda p: p["equipment"]["gates"].update(unknown={})):
            pilot = returning()
            change(pilot)
            self.guest(pilot)
            with self.subTest(line=change.__code__.co_firstlineno), self.assertRaises(save.Refused):
                self.payload()

        self.server()
        data = json.loads(self.snapshot.read_bytes())
        data["pilots"]["second"]["contracts"]["scout"]["run"] = "b"*64
        self.write(data)
        with self.assertRaisesRegex(save.Refused, "pilot 2: duplicate hunt run ID"):
            self.payload("server")

    def test_schema_defaults_and_credit_conversion(self):
        for version in range(1, 8):
            with self.subTest(version=version):
                pilot = {"verifier": "0"*64, "credits": 3}
                if version >= 2:
                    pilot["equipment"] = save.starter()
                if version >= 3:
                    pilot["cargo"] = {"starter": {}}
                if version >= 4:
                    pilot["ammo"] = dict.fromkeys(save.AMMO[:4], 20)
                if version >= 6:
                    pilot["boosts"] = {"starter": {}}
                if version == 7:
                    pilot = returning()
                self.write({"version": version, "pilots": {"guest": pilot}})
                rows = self.payload()
                if version < 7:
                    self.assertIn(("industry", 0), rows)
                    self.assertEqual(rows[1][1], 10000 if version < 4 else 20)
                    self.assertEqual(rows[1][5], 100)
                if version == 4:
                    del pilot["ammo"]
                    pilot["boosts"] = {"starter": {}}
                    self.write({"version": version, "pilots": {"guest": pilot}})
                    self.assertEqual(self.payload()[1][1], 10000)
        pilot = returning()
        pilot["uridium"] = 19
        for queue in pilot["skylab"]["robots"].values():
            queue["uridium"] = queue.pop("advanced")
            for robot in queue["active"]:
                if robot["kind"] == "advanced":
                    robot["kind"] = "uridium"
        self.write({"version": 5, "pilots": {"guest": pilot}})
        self.assertEqual(self.payload()[0][2], 7656221)
        self.assertEqual(self.payload()[0][2], 7656221)

    def test_journal_replacement_and_stale_compaction(self):
        self.server()
        before = self.contents()
        for _ in range(2):
            version, (first, second), count = save.read_copy(self.source, "server")
            self.assertEqual((version, count), (8, 2))
            self.assertEqual((first["ammo"]["x1"], second["ammo"]["x1"]), (492, 500))
            self.assertEqual(save.boosts(first["boosts"], first["equipment"]["ships"])["large"],
                             [7, 42, 0, 0, 0, 0, 4, 13, 45, 0, 0, 0])
        self.assertEqual(before, self.contents())
        # A compacted header and a checkpoint with the same absolute state
        # must project identically to replaying both newer transactions.
        data = json.loads(self.snapshot.read_bytes())
        saved = data["pilots"]["first"]
        saved["ammo"]["x1"] = 492
        saved["boosts"]["large"]["lasers"]["remaining"] = 42
        saved["boosts"]["large"]["shields"]["remaining"] = 12.25
        data["combat_journal"]["sequence"] = 6
        self.write(data)
        self.combat.write_bytes((json.dumps(data["combat_journal"]) + "\n").encode())
        self.assertEqual(save.read_copy(self.source, "server"), (8, [first, second], 0))

    def test_broken_journals(self):
        self.server()
        header = json.dumps(HEADER) + "\n"
        ammo = {"first": returning()["ammo"]}
        for text in ("", header[:-1], header + "partial", header + entry(6, ammo),
                     header + entry(5, ammo) * 2, header + entry(5), header + entry(5, {"missing": ammo["first"]}),
                     header + entry(5, {"first": {"x1": 1}}) + entry(6, ammo),
                     header + entry(5, boosts={"first": {"large": {}}}),
                     header + entry(5, ammo).replace("500", "501"), header.replace("a"*32, "b"*32),
                     header.replace("4", "5"), header.replace("4", "3"),
                     header.replace("4", "3") + entry(4, {"missing": ammo["first"]}),
                     header + entry(5, boosts={"first": {"starter": {}, "little": {}, "other": {}}}),
                     header + " " * save.JOURNAL_BYTES):
            with self.subTest(length=len(text)):
                self.combat.write_bytes(text.encode())
                before = self.contents()
                with self.assertRaises(save.Refused):
                    self.payload("server")
                self.assertEqual(before, self.contents())
        self.combat.unlink()
        with self.assertRaises(save.Refused):
            self.payload("server")

    def test_partial_copies_never_publish(self):
        self.server()
        data = json.loads(self.snapshot.read_bytes())
        header = json.dumps(HEADER).encode() + b"\n"
        for snapshot, combat in (
                (b'{"version":8,"pilots":{', header),
                (self.snapshot.read_bytes(), None),
                (self.snapshot.read_bytes(), header.replace(b"a"*32, b"f"*32)),
                (self.snapshot.read_bytes(), journal().encode()[:-2]),
                (json.dumps({"version": 8, "pilots": data["pilots"]}).encode(), header),
                (self.snapshot.read_bytes().replace(b'"second":', b'"first":'), header),
                (self.snapshot.read_bytes().replace(b'"first":', b'"unrelated":'), journal().encode())):
            self.snapshot.write_bytes(snapshot)
            if combat is None:
                self.combat.unlink()
            else:
                self.combat.write_bytes(combat)
            before = self.contents()
            with patch.object(save, "convert") as writer, self.assertRaises(save.Refused):
                save.rehearse(self.source, "server", self.output, Path(__file__))
            writer.assert_not_called()
            self.assertFalse(self.output.exists())
            self.assertEqual(before, self.contents())

    def test_unsupported_or_corrupt_state(self):
        for change in (
                lambda p: p.update(joining=True), lambda p: p.update(premium=1),
                lambda p: p.update(credits=True), lambda p: p.update(credits=1.5),
                lambda p: p.update(credits=2_000_000_001), lambda p: p.update(contracts={"heavy": {}}),
                lambda p: p["equipment"].update(expedition={"intel": 3}),
                lambda p: p["equipment"]["items"]["spare"].update(ship="missing", slot="laser2"),
                lambda p: p["equipment"]["items"]["laser"].update(level=-1),
                lambda p: p["equipment"]["items"]["spare"].update(model="slot-cpu-1", slot="extra1"),
                lambda p: p["equipment"]["story"].pop("channel"),
                lambda p: p["equipment"]["story"].update(step=3),
                lambda p: p["equipment"]["ships"].update(large="goliath\nend"),
                lambda p: p["skylab"]["shipment"].update(recipientId="gone"),
                lambda p: p["skylab"]["shipment"].update(delivered=True),
                lambda p: p["skylab"]["robots"]["prometiumCollector"]["active"][0].update(expiresAt=0),
                lambda p: p["cargo"]["large"].update(unknown=1),
                lambda p: p["boosts"]["large"]["lasers"].update(remaining=0.5),
                lambda p: p["ammo"].update(x2=-1)):
            pilot = returning()
            change(pilot)
            self.guest(pilot)
            with self.subTest(line=change.__code__.co_firstlineno), self.assertRaises(save.Refused):
                self.payload()

    def test_wrong_kind_interrupted_and_ambiguous(self):
        self.guest(returning())
        with self.assertRaises(save.Refused):
            self.payload("server")
        self.server()
        with self.assertRaises(save.Refused):
            self.payload()
        for suffix in (".tmp", ".lock", ".bak.tmp", ".combat.tmp"):
            extra = self.source / ("pilots.json" + suffix)
            extra.mkdir()
            with self.assertRaises(save.Refused):
                self.payload("server")
            extra.rmdir()
        for text in ('{"x":1,"x":2}', '{"x":NaN}', '{"x":Infinity}', '[1,'):
            with self.assertRaises(save.Refused):
                save.parse(text)

    def test_separate_destination_and_reimport(self):
        self.server()
        before = self.contents()

        def mock_writer(pilot, version, kind, helper, staging):
            # Exercise the publisher on hosts where native tests are disabled.
            file = staging / "converted.profile"
            file.write_bytes(str(list(save.rows(pilot, version, kind))).encode())
            return file

        def run(out, verify=False):
            return save.rehearse(self.source, "server", out, Path(__file__), verify)

        with patch.object(save, "convert", mock_writer):
            for bad in (self.source, self.source / "sub", self.root):
                with self.assertRaises(save.Refused):
                    run(bad)
            run(self.output)
            run(self.output, True)
            saved = self.output / "server/pilot-000001.profile"
            original = saved.read_bytes()
            saved.unlink()
            with self.assertRaisesRegex(save.Refused, "store contents"):
                run(self.output, True)
            self.assertFalse(saved.exists())
            saved.write_bytes(original)
            with self.assertRaises(save.Refused):
                run(self.output)
            file = self.output / "server/pilot-000002.profile"
            file.write_bytes(b"edited")
            with self.assertRaises(save.Refused):
                run(self.output, True)
            self.assertEqual(file.read_bytes(), b"edited")
            self.assertEqual(before, self.contents())
            data = json.loads(self.snapshot.read_bytes())
            data["pilots"]["second"]["equipment"].update(joining=True)
            self.write(data)
            with self.assertRaisesRegex(save.Refused, "pilot 2.*joining"):
                run(self.root / "refused")
            self.assertFalse((self.root / "refused").exists())
            self.assertFalse(list(self.root.glob(".rehearse-*")))


@unittest.skipUnless(sys.platform == "linux", "Native Linux C++17 profile rehearsal")
class ProfileTest(Copies):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.helper, cls.check = Path(temp.name) / "helper", Path(temp.name) / "check"
        for source, target in ((Path(save.__file__).with_suffix(".cpp"), cls.helper),
                               (Path(__file__).with_name("save_rehearsal.cpp"), cls.check)):
            subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-O2",
                            "-fno-exceptions", "-fno-rtti", source.resolve(), "-o", target],
                           cwd=temp.name, check=True, timeout=90)

    def test_round_trip_and_timed_delivery(self):
        for kind, name in (("guest", "guest.profile"), ("server", "pilot-000001.profile")):
            if kind == "guest":
                self.guest(returning())
            else:
                self.server()
            before = self.contents()
            output = self.root / (kind + "-store")
            command = [sys.executable, save.__file__, "--kind", kind, "--copy", self.source,
                       "--out", output, "--helper", self.helper]
            subprocess.run(command, check=True, timeout=30)
            profile = output / kind / name
            original = profile.read_bytes()
            self.assertEqual(len(original), 5532)
            self.assertEqual(original[:8], b"DBRP\x16\0\0\0")
            self.assertEqual(original[5448:5456], bytes((7, 5, 0, 1, 3, 33, 0, 0)))
            self.assertEqual(original[5480:5484], bytes((14, 12, 12, 2)))
            subprocess.run([*command, "--verify"], check=True, timeout=30)
            self.assertEqual(original, profile.read_bytes())
            self.assertEqual(self.contents(), before)
            working = self.root / name
            shutil.copyfile(profile, working)
            subprocess.run([self.check, kind, working], check=True, cwd=self.root, timeout=30)
            if kind == "server":
                second = output / kind / "pilot-000002.profile"
                subprocess.run([self.check, "world", profile, second], check=True, cwd=self.root, timeout=30)
                shutil.copyfile(second, working)
                subprocess.run([self.check, "pending", working], check=True, cwd=self.root, timeout=30)
            subprocess.run([*command, "--verify"], check=True, timeout=30)

    def test_premium_preserves_orders_across_flag_changes(self):
        # 140 units take 280 seconds or 140 seconds. A change after dispatch
        # only affects later orders, even if the current one is still in flight.
        for premium, duration in ((True, 280), (False, 140), (True, 140)):
            pilot = returning()
            pilot["premium"] = premium
            order = pilot["skylab"]["shipment"]
            order.update(dispatchedAt=200070 - duration)
            self.guest(pilot)
            output = self.root / f"trip-{premium}-{duration}"
            save.rehearse(self.source, "guest", output, self.helper)
            data = (output / "guest/guest.profile").read_bytes()
            self.assertEqual(int.from_bytes(data[5496:5500], "little"), premium)
            self.assertEqual(int.from_bytes(data[660:664], "little"), 200070 - duration)
            self.assertEqual(int.from_bytes(data[664:668], "little"), 200070)
            save.rehearse(self.source, "guest", output, self.helper, verify=True)

    def test_controller_inventory_and_previous_reader_input(self):
        pilot = returning()
        items = pilot["equipment"]["items"]
        items["spare-ammo-cpu"].update(enabled=True, ammo_type="x3")
        items["spare-generator-cpu"].update(enabled=True)
        items["repair-auto"].update(ship="", slot="")
        self.guest(pilot)
        save.rehearse(self.source, "guest", self.output, self.helper)
        data = (self.output / "guest/guest.profile").read_bytes()
        counts = tuple(int.from_bytes(data[i:i+4], "little") for i in range(5500, 5528, 4))
        self.assertEqual(counts, (1, 0, 0, 0, 0, 1, 1))
        save.rehearse(self.source, "guest", self.output, self.helper, verify=True)
        self.guest(returning())
        old = "".join(" ".join(map(str, row)) + "\n" for row in self.payload())
        old = old.replace("rehearsal-v22", "rehearsal-v21", 1)
        subprocess.run([self.helper], input=old.encode("ascii"), cwd=self.root, check=True, timeout=30)
        self.assertEqual((self.root / "converted.profile").stat().st_size, 5532)

    def test_expanded_slot_with_empty_base_slot(self):
        pilot = returning()
        items = pilot["equipment"]["items"]
        items["purchase-1"].update(ship="", slot="")
        self.guest(pilot)
        save.rehearse(self.source, "guest", self.output, self.helper)
        profile = (self.output / "guest/guest.profile").read_bytes()
        self.assertEqual(profile[5452:5456], bytes((3, 33, 0, 0)))
        pilot["equipment"]["items"] = dict(reversed(list(items.items())))
        self.guest(pilot)
        save.rehearse(self.source, "guest", self.output, self.helper, verify=True)
        # A Junction cannot be installed in its own expansion.
        items["junction-starter"]["slot"], items["purchase-3"]["slot"] = "extra4", "extra1"
        self.guest(pilot)
        with self.assertRaises(save.Refused):
            save.rehearse(self.source, "guest", self.root / "invalid", self.helper)

    def test_board_without_equipment_revision(self):
        for start in range(0, 12, 3):
            offers = list(save.HUNTS)[start:start+3]
            contracts = {key: hunt(key, str(i), 0, 10, start + i)
                         for i, key in reversed(list(enumerate(offers, 1)))}
            self.write({"version": 1, "pilots": {"guest": {
                "credits": 0, "verifier": "0"*64, "contracts": contracts}}})
            output = self.root / str(start)
            save.rehearse(self.source, "guest", output, self.helper)
            subprocess.run([self.check, "board", output / "guest/guest.profile"], check=True, timeout=30)
            self.write({"version": 1, "pilots": {"guest": {
                "credits": 0, "verifier": "0"*64, "contracts": dict(sorted(contracts.items()))}}})
            save.rehearse(self.source, "guest", output, self.helper, verify=True)

    def test_failed_second_profile_removes_staging(self):
        self.server()
        data = json.loads(self.snapshot.read_bytes())
        data["pilots"]["second"]["equipment"]["items"]["laser"]["slot"] = "laser5"
        self.write(data)
        before = self.contents()
        with self.assertRaisesRegex(save.Refused, "pilot 2: .*slot"):
            save.rehearse(self.source, "server", self.output, self.helper)
        self.assertEqual(self.contents(), before)
        self.assertEqual(list(self.root.iterdir()), [self.source])

    def test_new_and_returning_pilot(self):
        self.write({"version": 1, "pilots": {"guest": {"credits": 0, "verifier": "0"*64}}})
        save.rehearse(self.source, "guest", self.output, self.helper)
        pilot = returning()
        pilot["equipment"]["story"] = {"step": 3, "progress": 1}
        self.guest(pilot)
        save.rehearse(self.source, "guest", self.root / "returning", self.helper)

    def test_payable_legacy_contract_waits_for_open(self):
        self.write({"version": 1, "pilots": {"guest": {
            "credits": 50, "verifier": "0"*64, "contract": hunt("heavy", "a", 1, 1, 31000)}}})
        save.rehearse(self.source, "guest", self.output, self.helper)
        working = self.root / "payable.profile"
        shutil.copyfile(self.output / "guest/guest.profile", working)
        subprocess.run([self.check, "payable", working], check=True, timeout=30)
        save.rehearse(self.source, "guest", self.output, self.helper, verify=True)

    def test_ue_rejections(self):
        for change in (
                lambda p: p["equipment"]["ships"].update(little="liberator"),
                lambda p: p["equipment"]["items"]["rep-2"].update(slot="extra3"),
                lambda p: p["equipment"]["items"]["laser"].update(slot="laser5"),
                lambda p: p["equipment"]["items"]["lf-4"].update(specialization="Capacity"),
                lambda p: p["equipment"]["items"]["engine"].update(specialization="Hunter"),
                lambda p: p["equipment"]["items"]["reward"].update(specialization="Sprint"),
                lambda p: p["equipment"]["items"]["hst-2"].update(level=1, specialization="Power"),
                lambda p: p["equipment"]["items"]["repair-auto"].update(level=1, specialization="Recovery"),
                lambda p: p["equipment"]["items"]["purchase-5"].update(level=1, specialization="Power"),
                lambda p: p["equipment"]["items"].pop("junction-large"),
                lambda p: p["equipment"]["items"]["purchase-5"].update(slot="extra6"),
                lambda p: p["equipment"]["items"]["purchase-5"].update(model="ammo-cpu"),
                lambda p: p["equipment"]["items"]["purchase-3"].update(model="slot-cpu-1"),
                lambda p: p["equipment"]["items"].pop("purchase-6"),
                lambda p: p["equipment"].update(revision=1),
                lambda p: p["equipment"]["research"]["skills"].update(shield_harmonics=1),
                lambda p: p["equipment"]["side_quests"].update(tracked=0),
                lambda p: p["equipment"].update(story={"step": 3, "progress": 2}),
                lambda p: p["cargo"]["little"].update(prometium=999),
                lambda p: p["skylab"]["modules"]["basic"]["upgrade"].update(startedAt=199950),
                lambda p: p["skylab"]["shipment"].update(arrivesAt=200060),
                lambda p: p["skylab"]["shipment"].update(id="shipment-90"),
                lambda p: p["skylab"]["robots"]["prometiumCollector"]["active"].pop()):
            pilot = returning()
            change(pilot)
            self.guest(pilot)
            with self.subTest(line=change.__code__.co_firstlineno), self.assertRaises(save.Refused):
                save.rehearse(self.source, "guest", self.output, self.helper)
            self.assertFalse(self.output.exists())
