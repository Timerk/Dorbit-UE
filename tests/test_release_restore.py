"""Rehearse release replacement on disposable stores only. See Unreal/RELEASE_REHEARSAL.md."""
from contextlib import contextmanager
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import unittest
from unittest.mock import patch

import test_pilot_access as access
import test_player_trading as trading
import test_save_rehearsal as migration

from Unreal import flight_wire as wire


def manifest(directory):
    """Include empty directories, owner and permissions. Never log the result."""
    entries = {}
    for path in (directory, *directory.rglob("*")):
        info = path.stat()
        digest = hashlib.sha256(path.read_bytes()).digest() if path.is_file() else None
        entries[path.relative_to(directory)] = info.st_uid, info.st_gid, info.st_mode, digest
    return entries


class ImportRestore(migration.ProfileTest):
    def test_restore_synthetic_inputs_and_profiles(self):
        for kind in ("guest", "server"):
            if kind == "guest":
                self.guest(migration.returning())
            else:
                self.server()
            work = self.root / kind
            baseline = shutil.copytree(self.source, work / "baseline")
            original = manifest(baseline)
            verified = work / "verified"

            def convert(source, output, *options):
                subprocess.run([sys.executable, migration.save.__file__, "--kind", kind, "--copy", source,
                                "--out", output, "--helper", self.helper, *options], check=True, timeout=30)

            convert(self.source, verified)
            converted = manifest(verified)
            convert(self.source, verified, "--verify")
            self.assertTrue(manifest(self.source) == original)
            for attempt in ("candidate", "rollback"):
                copy = shutil.copytree(verified, work / attempt)
                self.assertTrue(manifest(copy) == converted)
                profiles = sorted((copy / kind).glob("*.profile"))
                self.assertEqual(len(profiles), 1 if kind == "guest" else 2)
                if kind == "server":
                    subprocess.run([self.check, "world", *profiles], check=True, timeout=30)
                    subprocess.run([self.check, "pending", profiles[1]], check=True, timeout=30)
                subprocess.run([self.check, kind, profiles[0]], check=True, timeout=30)
                self.assertTrue(manifest(copy) != converted)

            restored = shutil.copytree(baseline, work / "restored")
            self.assertTrue(manifest(restored) == original)
            convert(restored, verified, "--verify")
            convert(restored, work / "reimport")
            self.assertTrue(manifest(work / "reimport") == manifest(verified) == converted)
            self.assertTrue(manifest(restored) == manifest(baseline) == original)


class IssuedPilot(trading.Pilot):
    def __init__(self, case, file):
        self.peer, _ = case.login(file)
        self.key = bytes(16)
        self.sequence = self.request = 0
        self.read(lambda: True)


PREVIOUS = os.getenv("DORBIT_TEST_PREVIOUS_SERVER")
BASELINES = {"30": (0x1E425244, 10404), "31": (0x1F425244, 10428), "32": (0x20425244, 12588)}
CANDIDATE = wire.VERSION


@unittest.skipUnless(PREVIOUS, "Set DORBIT_TEST_PREVIOUS_SERVER to the matching previous Linux binary")
class IssuedRestore(access.PilotAccessTest):
    def login(self, file, *, premium=False):
        if wire.VERSION == CANDIDATE:
            return super().login(file, premium=premium)
        # The current game must reject an old challenge. Use the independent
        # reference client only for the previous release and its rollback.
        peer, challenge = self.connect()
        peer.sendall(access.proof(file, challenge))
        return peer, wire.snapshot(peer, premium=premium)

    @contextmanager
    def release(self, binary, store):
        executable = Path(binary).resolve()
        self.args[:3] = executable, "--map", executable.with_name("map1.colliders")
        version, size = wire.VERSION, wire.SNAPSHOT_SIZE
        if binary == PREVIOUS:
            version, size = BASELINES[os.getenv("DORBIT_TEST_PREVIOUS_PROTOCOL", "30")]
        with patch.multiple(wire, VERSION=version, SNAPSHOT_SIZE=size):
            with self.authority(store):
                yield

    def balances(self, sender, recipient):
        # Tern I Hunter +1 occupies entry 11 of the first storage row.
        pair = []
        for pilot in (sender, recipient):
            grades = wire.snapshot(pilot.peer, engineering=True)[-1]
            pair.append((pilot.credits, pilot.stored, grades[360 + 10]))
        return pair

    def test_trade_restart_and_restore(self):
        (self.directory / "automation-only").mkdir()
        newcomer = self.issue("newcomer", "third")
        with self.release(PREVIOUS, self.directory):
            pilot = IssuedPilot(self, self.first)
            pilot.send(2)  # Buy one spare Tern I.
            self.assertEqual((pilot.credits, pilot.stored), (8000, 1))
            pilot.close()

        # Seed only this stopped synthetic v21 profile with a single upgrade's materials.
        path, = self.directory.glob("*.profile")
        data = bytearray(path.read_bytes())
        self.assertEqual((len(data), data[:8]), (5504, b"DBRP\x15\0\0\0"))
        struct.pack_into("<2I", data, 152, 2, 1)
        digest = 2166136261
        for byte in data[:-4]:
            digest = ((digest ^ byte) * 16777619) & 0xffffffff
        struct.pack_into("<I", data, len(data) - 4, digest)
        path.write_bytes(data)
        with self.release(PREVIOUS, self.directory):
            peer, _ = self.login(self.first)
            peer.sendall(wire.command(bytes(16), wire.VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0,
                                      action=570, request=1, transaction=2, manifest=(1, 12, 0, 0, 1, 11, 0, 0)))
            for _ in range(20):
                _, ack, _, view, *_, grades = wire.snapshot(peer, engineering=True)
                if ack:
                    break
            self.assertEqual((ack, view[17], view[32], grades[370]), (1, 7750, 2, 1))
            peer.close()
            self.login(self.other)[0].close()

        checkpoint = shutil.copytree(self.directory, self.work / "checkpoint")
        before = manifest(checkpoint)
        self.assertTrue(manifest(self.directory) == before)
        candidate = shutil.copytree(checkpoint, self.work / "candidate")
        self.assertTrue(manifest(candidate) == before)
        initial = [(7750, 1, 1), (18000, 0, 0)]
        changed = [(7850, 0, 0), (17900, 1, 1)]
        with self.release(access.SERVER, candidate):
            a, b = IssuedPilot(self, self.first), IssuedPilot(self, self.other)
            self.assertEqual(self.balances(a, b), initial)
            self.assertEqual(self.login(newcomer)[1][3][17], 18000)
            trading.PlayerTradingTest.begin(self, a, b)
            a.send(trading.OFFER, items=(42,))  # Tern I Hunter +1.
            b.read(lambda: b.version == 2)
            self.assertEqual(b.other, (0, (42,)))
            b.send(trading.OFFER, credits=100)
            a.read(lambda: a.version == 3)
            a.send(trading.CONFIRM)
            b.send(trading.CONFIRM)
            a.read(lambda: not a.partner)
            self.assertEqual((a.result, b.result), (1, 1))
            a.close()
            b.close()
        with self.release(access.SERVER, candidate):
            self.assertEqual(self.balances(IssuedPilot(self, self.first), IssuedPilot(self, self.other)), changed)
        upgraded = list(candidate.glob("*.profile"))
        self.assertEqual(len(upgraded), 3)
        for path in upgraded:
            data = path.read_bytes()
            self.assertEqual((len(data), data[:8]), (5532, b"DBRP\x16\0\0\0"))
        after = manifest(candidate)
        restored = shutil.copytree(checkpoint, self.work / "rollback")
        self.assertTrue(manifest(restored) == before)
        with self.release(PREVIOUS, restored):
            self.assertEqual(self.balances(IssuedPilot(self, self.first), IssuedPilot(self, self.other)), initial)
        self.assertEqual(len(list(restored.glob("*.profile"))), 2)
        self.assertTrue(manifest(candidate) == after)
        self.assertTrue(manifest(checkpoint) == manifest(self.directory) == before)


def load_tests(loader, tests, pattern):
    # Share fixture setup without repeating the two inherited test suites.
    return unittest.TestSuite([ImportRestore("test_restore_synthetic_inputs_and_profiles"),
                               IssuedRestore("test_trade_restart_and_restore")])
