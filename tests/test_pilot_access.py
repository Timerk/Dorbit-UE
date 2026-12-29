"""Opt-in native Linux checks. Only loopback and newly issued temporary pilot files."""
from contextlib import contextmanager
import hashlib
import hmac
import json
import os
from pathlib import Path
import select
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
import unittest

from Unreal import flight_wire as wire


ROOT = Path(__file__).resolve().parents[1]
SERVER = os.getenv("DORBIT_TEST_PILOT_SERVER")
ISSUE = ROOT / "Unreal/Tools/pilots.py"
MAP = ROOT / "Unreal/Server/map1.colliders"
CHALLENGE = struct.Struct("<4sI32s")
RESPONSE = struct.Struct("<4sI32s32s")


def proof(file, challenge):
    # Independent reference, matching the Godot SHA256(text) / HMAC(raw nonce).
    credential = json.loads(file.read_bytes())
    verifier = hashlib.sha256(credential["token"].encode()).digest()
    _, version, nonce = CHALLENGE.unpack(challenge)
    return RESPONSE.pack(b"PLR1", version, credential["id"].encode(), hmac.digest(verifier, nonce, "sha256"))


@unittest.skipUnless(SERVER and sys.platform == "linux", "Set DORBIT_TEST_PILOT_SERVER to a native Linux build")
class PilotAccessTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        binaries = tempfile.TemporaryDirectory()
        cls.addClassCleanup(binaries.cleanup)
        cls.client = Path(binaries.name) / "probe"
        subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", ROOT / "tests/pilot_access.cpp",
                        "-o", cls.client, "-lcrypto"], check=True, timeout=60)

    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.work = Path(work.name)
        self.directory = self.work / "authority"
        self.registry = self.directory / "pilots.access"
        self.first = self.issue("alex", "first", "--init")
        self.other = self.issue("b_-" + "2" * 29, "other")
        self.args = [Path(SERVER).resolve(), "--map", MAP, "--bind", "127.0.0.1"]

    def issue(self, pilot, name, *options, succeeds=True):
        file = self.work / (name + ".pilot.json")
        run = subprocess.run([sys.executable, ISSUE, self.directory, pilot, file, *options],
                             capture_output=True, timeout=5)
        self.assertEqual(run.returncode == 0, succeeds)
        if succeeds:
            self.assertEqual(file.stat().st_mode & 0o777, 0o600)
            self.assertEqual(self.registry.stat().st_mode & 0o777, 0o600)
            data = json.loads(file.read_bytes())
            self.assertEqual(set(data), {"id", "token"})
            self.assertEqual(data["id"], pilot)
            token = data["token"].encode()
            self.assertFalse(token in run.stdout + run.stderr + self.registry.read_bytes())
        return file

    @contextmanager
    def authority(self, directory=None):
        with socket.socket() as reservation:
            reservation.bind(("127.0.0.1", 0))
            self.endpoint = reservation.getsockname()
        args = [*self.args, "--port", str(self.endpoint[1]), "--pilots", directory or self.directory]
        if (Path(args[-1]) / "automation-only").is_dir():
            args[-2] = "--test-pilots"
        with subprocess.Popen(args, cwd=self.work, stdout=subprocess.PIPE, stderr=subprocess.STDOUT) as server:
            try:
                self.assertTrue(select.select([server.stdout], [], [], 5)[0])
                self.assertTrue(server.stdout.readline().startswith(b"DORBIT_SERVER_READY"))
                yield
            finally:
                server.terminate()
                try:
                    output = server.communicate(timeout=5)[0]
                except subprocess.TimeoutExpired:
                    server.kill()
                    raise
                self.assertEqual(server.returncode, 0)
                for file in self.work.glob("*.pilot.json"):
                    token = json.loads(file.read_bytes())["token"].encode()
                    self.assertFalse(token in output or hashlib.sha256(token).hexdigest().encode() in output)

    def connect(self):
        peer = socket.create_connection(self.endpoint, timeout=3)
        self.addCleanup(peer.close)
        challenge = bytearray()
        while len(challenge) < CHALLENGE.size:
            part = peer.recv(CHALLENGE.size - len(challenge))
            self.assertTrue(part)
            challenge.extend(part)
        self.assertEqual(CHALLENGE.unpack(challenge)[:2], (b"PLC1", wire.VERSION))
        return peer, bytes(challenge)

    def login(self, file, *, premium=False):
        peer, challenge = self.connect()
        run = subprocess.run([self.client], input=challenge + file.read_bytes(), capture_output=True, timeout=5)
        self.assertEqual(run.returncode, 0)
        self.assertTrue(hmac.compare_digest(run.stdout, proof(file, challenge)))
        peer.sendall(run.stdout[:13])
        time.sleep(.04)
        peer.sendall(run.stdout[13:])
        return peer, wire.snapshot(peer, premium=premium)

    def closed(self, peer):
        try:
            self.assertEqual(peer.recv(1), b"")
        except ConnectionResetError:
            pass

    def test_issued_start_needs_no_advance(self):
        with self.authority():
            peer, (_, _, _, view, contacts, *_) = self.login(self.first)
            self.assertEqual((view[17], view[21], view[32]), (0, 10000, 0))
            # The third patrol occupies a deep survey site on ordinary
            # authorities, well beyond its fixed flight-check position.
            scout = contacts[2]
            self.assertEqual((scout[8:10], scout[37]), ((3, 1), 0))
            self.assertGreater(sum(axis * axis for axis in scout[:3]), 200000 ** 2)
            peer.sendall(wire.command(bytes(16), wire.VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0,
                                      action=4, request=1, transaction=1))
            for _ in range(20):
                _, ack, _, view, *_ = wire.snapshot(peer)
                if ack:
                    break
            self.assertEqual((ack, view[17], view[21], view[32]), (1, 0, 10000, 0))
        with self.authority():
            self.assertEqual(self.login(self.first)[1][3][17], 0)

    def test_issued_berth_is_visible_to_observer_only_after_launch(self):
        def command(number, life, action=0):
            return wire.command(bytes(16), wire.VERSION, number, 1, 0, 0, 0, 0, 0, 0, 0,
                                life=life, action=action, request=number if action else 0)

        def until(peer, condition):
            for _ in range(50):
                _, ack, ships, *_ = wire.snapshot(peer)
                if condition(ack, ships):
                    return ships
            self.fail("No matching berth snapshot")

        with self.authority():
            peer, (owner, _, ships, *_) = self.login(self.first)
            self.assertEqual((ships[owner][15], ships[owner][18]), (0, 1))
            observer, (_, _, others, *_) = self.login(self.other)
            self.assertEqual(others[owner][18], 1)
            peer.sendall(command(1, 0))
            before = until(peer, lambda ack, _: ack >= 1)
            self.assertEqual(before[owner][:3], ships[owner][:3])
            peer.sendall(command(2, 0, 6))
            launched = until(observer, lambda _, s: not s[owner][18])
            self.assertEqual(launched[owner][15], 1)
            until(peer, lambda ack, s: ack >= 2 and not s[owner][18])
            # Leave enough authority ticks between distinct station orders.
            for _ in range(4):
                wire.snapshot(peer)
            peer.sendall(command(3, 1, 572))
            returned = until(observer, lambda _, s: s[owner][18])
            self.assertEqual(returned[owner][15], 2)
            peer.sendall(command(4, 1, 6))
            stale = until(peer, lambda ack, _: ack >= 4)
            self.assertEqual((stale[owner][15], stale[owner][18]), (2, 1))

    def test_offline_premium_preserves_active_shipment(self):
        def toggle(mode, *, pilot="alex", succeeds=False):
            run = subprocess.run([self.args[0], "--pilots", self.directory, "--premium", pilot, mode],
                                 cwd=self.work, timeout=5, capture_output=True)
            self.assertEqual(run.returncode == 0, succeeds, run.stderr)
            self.assertNotIn(b"DORBIT_SERVER_READY", run.stdout)

        def contents():
            return {p: p.read_bytes() for p in self.directory.iterdir()}

        before = contents()
        toggle("on")  # Issued but no profile yet.
        self.assertEqual(contents(), before)
        with self.authority():
            _, snapshot = self.login(self.first, premium=True)
            self.assertEqual(snapshot[-1], 0)
            profile, = self.directory.glob("*.profile")
            self.login(self.other)
            toggle("on")  # The live authority holds the same directory lock.
        before = contents()
        toggle("on", pilot="unknown")
        toggle("yes")
        profile.write_bytes(before[profile][:-1])
        toggle("on")
        self.assertEqual(profile.read_bytes(), before[profile][:-1])
        profile.write_bytes(before[profile])
        pending = self.directory / "trade.pending"
        pending.write_bytes(b"interrupted")
        toggle("on")
        self.assertEqual(pending.read_bytes(), b"interrupted")
        pending.unlink()
        self.assertEqual(contents(), before)
        toggle("on", succeeds=True)
        changed = contents()
        self.assertEqual(changed[profile][:5496], before[profile][:5496])
        self.assertEqual(struct.unpack_from("<I", changed[profile], 5496), (1,))
        self.assertEqual(changed, {**before, profile: changed[profile]})
        toggle("on", succeeds=True)
        self.assertEqual(contents(), changed)

        ore = (200, 200, 0, 0, 0, 0, 0, 0)
        with self.authority():
            peer, snapshot = self.login(self.first, premium=True)
            self.assertEqual(snapshot[-1], 1)
            self.assertEqual(self.login(self.other, premium=True)[1][-1], 0)
            peer.sendall(wire.command(bytes(16), wire.VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0,
                                      action=250, request=1, transaction=1, manifest=ore))
            for _ in range(20):
                _, ack, _, view, *_ = wire.snapshot(peer)
                if ack:
                    break
            self.assertEqual((ack, view[32:35]), (1, (1, 1, 0)))
            # The full owner snapshot includes all 48 collector fields.
            order = view[220:231]
            self.assertEqual(order[:9], ore + (1,))
            self.assertEqual(order[10] - order[9], 400)
        before = contents()
        toggle("off", succeeds=True)
        self.assertEqual(profile.read_bytes()[:5496], before[profile][:5496])
        with self.authority():
            _, snapshot = self.login(self.first, premium=True)
            self.assertEqual((snapshot[-1], snapshot[3][220:231]), (0, order))

    def test_interop_duplicate_and_rotation(self):
        (self.directory / "automation-only").mkdir()
        with self.authority():
            peer, (owner, ack, ships, *_) = self.login(self.first)
            self.assertEqual((ack, list(ships)), (0, [owner]))
            self.assertEqual(ships[owner][18], 0)  # Funded --test-pilots starts aloft.
            duplicate, challenge = self.connect()
            duplicate.sendall(proof(self.first, challenge))
            self.closed(duplicate)
            peer.sendall(wire.command(bytes(16), wire.VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0,
                                      action=4, request=1, transaction=1))
            for _ in range(20):
                current, ack, _, view, *_ = wire.snapshot(peer)
                if ack:
                    break
            self.assertEqual((current, ack, view[21]), (owner, 1, 10100))
            # The operator command runs a separate process. Check it after
            # the purchase so its startup cannot queue stale snapshots.
            self.issue("alex", "busy", "--rotate", succeeds=False)
            other, (second, _, ships, view, *_) = self.login(self.other)
            self.assertEqual((set(ships), view[21]), ({owner, second}, 10000))
            self.assertNotEqual(owner, second)
            self.assertEqual(len(list(self.directory.glob("*.profile"))), 2)

        updated = self.issue("alex", "replacement", "--rotate")
        with self.authority():
            stale, challenge = self.connect()
            stale.sendall(proof(self.first, challenge))
            self.closed(stale)
            resumed, (_, _, _, view, *_) = self.login(updated)
            self.assertEqual(view[21], 10100)
            _, (_, _, _, view, *_) = self.login(self.other)
            self.assertEqual(view[21], 10000)
            self.assertEqual(len(list(self.directory.glob("*.profile"))), 2)
            # Authenticated gameplay cannot switch accounts via the old key field.
            resumed.sendall(wire.command(os.urandom(16), wire.VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
            for _ in range(8):
                try:
                    state = wire.snapshot(resumed)
                except ConnectionError:
                    break
                self.assertEqual(state[1], 0)
            else:
                self.fail("Server accepted a private key on an issued connection")

    def test_stopped_store_upgrade_and_rollback(self):
        (self.directory / "automation-only").mkdir()
        # Use only synthetic pilots in disposable directories. Exercise a
        # candidate and a rollback without ever running against the checkpoint.
        def claim(peer):
            peer.sendall(wire.command(bytes(16), wire.VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0,
                                      action=4, request=1, transaction=1))
            for _ in range(20):
                _, ack, _, view, *_ = wire.snapshot(peer)
                if ack:
                    self.assertEqual((ack, view[21]), (1, 10100))
                    return
            self.fail("Pilot purchase was never acknowledged")

        with self.authority():
            peer, _ = self.login(self.first)
            claim(peer)
            self.login(self.other)
        checkpoint = shutil.copytree(self.directory, self.work / "checkpoint")
        self.assertEqual(len(list(checkpoint.glob("*.profile"))), 2)

        def contents(root):
            return {file.relative_to(root): None if file.is_dir() else file.read_bytes()
                    for file in root.rglob("*")}

        original = contents(checkpoint)
        candidate = shutil.copytree(checkpoint, self.work / "candidate")
        with self.authority(candidate):
            self.assertEqual(self.login(self.first)[1][3][21], 10100)
            other, snapshot = self.login(self.other)
            self.assertEqual(snapshot[3][21], 10000)
            claim(other)
        with self.authority(candidate):
            self.assertEqual(self.login(self.other)[1][3][21], 10100)
        restored = shutil.copytree(checkpoint, self.work / "rollback")
        with self.authority(restored):
            self.assertEqual(self.login(self.first)[1][3][21], 10100)
            self.assertEqual(self.login(self.other)[1][3][21], 10000)
        # Do not expose any file content in assertion diagnostics.
        self.assertTrue(contents(checkpoint) == original == contents(self.directory))

    def test_one_attempt_per_nonce(self):
        with self.authority():
            abandoned, challenge = self.connect()
            replay = proof(self.first, challenge)
            abandoned.close()
            for kind in ("replay", "unknown", "bad_version", "wrong", "private"):
                with self.subTest(kind=kind):
                    peer, fresh = self.connect()
                    self.assertNotEqual(fresh, challenge)
                    valid = proof(self.first, fresh)
                    response = {"replay": replay, "unknown": valid[:8] + b"nope" + valid[12:],
                                "bad_version": valid[:4] + bytes(4) + valid[8:],
                                "wrong": valid[:40] + proof(self.other, fresh)[40:],
                                "private": wire.command(os.urandom(16), wire.VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0)}[kind]
                    peer.sendall(response + valid)
                    self.closed(peer)
            self.assertFalse(list(self.directory.glob("*.profile")))
            stalled, challenge = self.connect()
            stalled.sendall(proof(self.first, challenge)[:12])
            _, (_, _, ships, *_) = self.login(self.other)
            self.assertEqual(len(ships), 1)
            stalled.settimeout(7)
            self.closed(stalled)
            self.assertEqual(len(list(self.directory.glob("*.profile"))), 1)

    def test_refuse_downgrade_and_damaged_registry(self):
        original = self.registry.read_bytes()
        self.issue("alex", "duplicate", succeeds=False)
        self.issue("new", "unused", "--rotate", succeeds=False)
        self.issue("alex", "first", "--rotate", succeeds=False)
        self.issue("Upper", "invalid", succeeds=False)
        self.assertTrue(self.registry.read_bytes() == original)
        for flags, data in [
                (["--profiles", self.directory], original),
                (["--test-pilots", self.directory], original),
                (["--pilots", self.directory, "--profiles", self.work / "other"], original),
                (["--pilots", self.directory], original[:-1]),
                (["--pilots", self.directory], original.replace(b"end\n", original.splitlines()[1] + b"\nend\n")),
                (["--pilots", self.directory], None),
                (["--profiles", self.directory], None)]:
            if data is None:
                self.registry.unlink(missing_ok=True)
            else:
                self.registry.write_bytes(data)
            run = subprocess.run([*self.args, "--port", "37777", *flags], cwd=self.work,
                                 timeout=3, capture_output=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertNotIn(b"DORBIT_SERVER_READY", run.stdout)

    def test_client_rejects_bad_files_and_wrong_protocol(self):
        challenge = CHALLENGE.pack(b"PLC1", wire.VERSION, os.urandom(32))
        valid = self.first.read_bytes()
        previous = CHALLENGE.pack(b"PLC1", 0x1C425244, os.urandom(32))
        for payload in [previous + valid, challenge + b"{}", challenge + valid + b"trailing",
                        challenge + valid.replace(b"alex", b"ALEX"), challenge + valid.replace(b"token", b"id"),
                        challenge + valid.replace(b'"token": "', b'"token": "0'),
                        bytes(8) + challenge[8:] + valid]:
            run = subprocess.run([self.client], input=payload, capture_output=True, timeout=5)
            self.assertNotEqual(run.returncode, 0)
            self.assertFalse(run.stdout or run.stderr)
