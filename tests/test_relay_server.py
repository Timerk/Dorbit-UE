"""Opt-in local Linux authority test. Uses only disposable profiles and loopback."""
from contextlib import contextmanager
import math
import os
from pathlib import Path
import socket
import struct
import subprocess
import tempfile
import time
import unittest

from Unreal import flight_wire as wire


SERVER = os.getenv("DORBIT_TEST_RELAY_SERVER")
COLLIDERS = Path(__file__).resolve().parents[1] / "Unreal/Server/map1.colliders"


@contextmanager
def authority(work):
    with socket.socket() as reservation:
        reservation.bind(("127.0.0.1", 0))
        endpoint = reservation.getsockname()
    args = [Path(SERVER).resolve(), "--map", COLLIDERS, "--port", str(endpoint[1])]
    if (Path(work) / "profiles" / "automation-only").is_dir():
        args.extend(["--test-profiles", "profiles"])
    with subprocess.Popen(args, cwd=work, stdout=subprocess.PIPE, text=True) as server:
        try:
            deadline = time.monotonic() + 5
            while server.poll() is None and time.monotonic() < deadline:
                try:
                    peer = socket.create_connection(endpoint, timeout=3)
                except OSError:
                    time.sleep(.05)
                    continue
                with peer:
                    yield peer, endpoint
                return
            raise RuntimeError("Cannot start disposable flight server")
        finally:
            server.terminate()
            try:
                server.wait(timeout=5)
            except subprocess.TimeoutExpired:
                server.kill()
                raise


def send(peer, key, sequence=1, **options):
    peer.sendall(wire.command(key, wire.VERSION, sequence, 0, 0, 0, 0, 0, 0, 0, 0, **options))
    return wire.snapshot(peer)


@unittest.skipUnless(SERVER, "Set DORBIT_TEST_RELAY_SERVER to a local Linux DorbitServer executable")
class RelayServerTest(unittest.TestCase):
    def test_private_store_cannot_switch_starting_balances(self):
        with tempfile.TemporaryDirectory() as work:
            args = [Path(SERVER).resolve(), "--map", COLLIDERS, "--port", "37777"]
            directory = Path(work) / "profiles"
            directory.mkdir()
            def refuse(flag):
                result = subprocess.run([*args, flag, directory], cwd=work, capture_output=True, timeout=5)
                self.assertEqual(result.returncode, 2)
                self.assertNotIn(b"DORBIT_SERVER_READY", result.stdout)
            refuse("--test-profiles")
            (directory / "automation-only").mkdir()
            refuse("--profiles")

    def test_engineering_purchase_replay_and_restart(self):
        with tempfile.TemporaryDirectory() as work:
            key = os.urandom(16)
            with authority(work) as (peer, _):
                _, _, _, fresh, *_ = send(peer, key)
                self.assertEqual((fresh[17], fresh[21], fresh[32]), (0, 10000, 0))
            path, = (Path(work) / "profiles").glob("*.profile")
            data = bytearray(path.read_bytes())
            # Reopen as v18 with two ranks of materials and a recovered memory.
            data = data[:3556]
            struct.pack_into("<I", data, 4, 18)
            struct.pack_into("<I", data, 12, 18000)
            struct.pack_into("<2I", data, 152, 6, 3)
            struct.pack_into("<I", data, 3548, 1)
            digest = 2166136261
            for byte in data[:-4]:
                digest = ((digest ^ byte) * 16777619) & 0xffffffff
            struct.pack_into("<I", data, 3552, digest)
            path.write_bytes(data)
            with authority(work) as (peer, endpoint):
                order = (19, 1, 1, 0, 1, 1, 0, 0)
                for sequence in range(1, 5):
                    peer.sendall(wire.command(key, wire.VERSION, sequence, 0, 0, 0, 0, 0, 0, 0, 0,
                                              action=570, request=1, transaction=1, manifest=order))
                    owner, _, ships, view, *_, grades = wire.snapshot(peer, engineering=True)
                    self.assertEqual((view[17], view[32], grades[46], ships[owner][19]), (17050, 1, 1, 4108))
                with socket.create_connection(endpoint, timeout=3) as observer:
                    observer.sendall(wire.command(os.urandom(16), wire.VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
                    self.assertFalse(any(wire.snapshot(observer, engineering=True)[-1]))
            self.assertEqual(path.stat().st_size, 5504)
            with authority(work) as (peer, _):
                owner, _, ships, view, *_ = send(peer, key, action=570, request=1, transaction=2, manifest=order)
                self.assertNotEqual(view[34], 0)
                self.assertEqual((view[17], view[32], ships[owner][19]), (17050, 1, 4108))

    def test_utility_orders_and_automatic_supply(self):
        with tempfile.TemporaryDirectory() as work:
            key = os.urandom(16)
            with authority(work) as (peer, _):
                send(peer, key)
            path, = (Path(work) / "profiles").glob("*.profile")
            # A v19 pilot with funds and one unit for each generator.
            data = bytearray(path.read_bytes()[:5436])
            struct.pack_into("<I", data, 4, 19)
            struct.pack_into("<II", data, 12, 4_000_000, 999)
            struct.pack_into("<II", data, 56, 1, 1)
            digest = 2166136261
            for byte in data[:-4]:
                digest = ((digest ^ byte) * 16777619) & 0xffffffff
            struct.pack_into("<I", data, 5432, digest)
            path.write_bytes(data)
            with authority(work) as (peer, endpoint):
                for sequence, action in enumerate((582, 583, 586, 587, 593, 595), 1):
                    peer.sendall(wire.command(key, wire.VERSION, sequence, 0, 0, 0, 0, 0, 0, 0, 0,
                                              action=action, request=sequence, transaction=sequence))
                    for _ in range(10):
                        view = wire.snapshot(peer)[3]
                        if view[33] == sequence:
                            break
                    self.assertEqual(view[32:35], (sequence, sequence, 0))
                    # Station actions have a six-tick cooldown.
                    wire.snapshot(peer)
                    wire.snapshot(peer)
                for _ in range(30):
                    owner, _, ships, view, *_, utilities = wire.snapshot(peer, utilities=True)
                    if view[21] == 10999 and view[-3] == 6:
                        break
                self.assertEqual(utilities[:4], (0, 0, 1, 1))
                self.assertEqual(utilities[8:12], (12, 0, 12, 0))
                self.assertEqual((view[17], view[21], view[23], view[32]), (999000, 10999, 0, 6))
                self.assertEqual((view[-6], view[-3], ships[owner][19]), (7, 6, 4920))
                with socket.create_connection(endpoint, timeout=3) as observer:
                    observer.sendall(wire.command(os.urandom(16), wire.VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
                    self.assertFalse(any(wire.snapshot(observer, utilities=True)[-1]))
            with authority(work) as (peer, _):
                owner, _, ships, view, *_ = send(peer, key)
                self.assertEqual((view[17], view[21], view[23], view[32]), (999000, 10999, 0, 6))
                self.assertEqual((view[-6], view[-3], ships[owner][19]), (7, 6, 4920))

    def test_jam_repair_transit_and_restart(self):
        with tempfile.TemporaryDirectory() as work:
            # This route flies a fixed bearing past the old patrols.
            (Path(work) / "profiles" / "automation-only").mkdir(parents=True)
            builder, helper = os.urandom(16), os.urandom(16)
            with authority(work) as (peer, _):
                send(peer, builder)
            # Seed the offline builder in this temporary directory only. No
            # test action, position override or profile upload on the socket.
            path, = (Path(work) / "profiles").glob("*.profile")
            data = bytearray(path.read_bytes())
            self.assertEqual((len(data), struct.unpack_from("<I", data, 4)[0]), (5504, 21))
            data[3400] = 22
            struct.pack_into("<I", data, 3548, 17)  # Only the builder has M1 and M5 memories.
            struct.pack_into("<3I", data, 3500, 15, 15, 6)
            digest = 2166136261
            for byte in data[:-4]:
                digest = ((digest ^ byte) * 16777619) & 0xffffffff
            struct.pack_into("<I", data, len(data) - 4, digest)
            path.write_bytes(data)

            with authority(work) as (peer, endpoint):
                owner, _, ships, view, _, _, _, story, *_, field, _ = send(peer, helper, action=270, request=1)
                self.assertEqual((story[0], field[:13], field[13]), (0, (0,) * 13, 3))
                self.assertNotEqual(view[34], 0)
                self.assertEqual(ships[owner][15], 0)
                # Fly up and to starboard between the launch lane and the
                # Scouts, coast out of cruise, then brake inside the field.
                goal = (63500, 33000, 20000)
                yaw = math.degrees(math.atan2(goal[1], goal[0]))
                pitch = math.degrees(math.atan2(goal[2], math.hypot(*goal[:2])))
                seq = 1
                for _ in range(400):
                    distance = math.dist(ships[owner][:3], goal)
                    peer.sendall(b"".join(wire.command(
                        helper, wire.VERSION, seq + i, int(distance > 2600), 0, 0, 0,
                        yaw, pitch, int(distance > 24000), 0) for i in (1, 2, 3)))
                    seq += 3
                    _, _, ships, view, *_, field, _ = wire.snapshot(peer)
                    if field[13] == 2:
                        break
                self.assertEqual((field[7], field[13], view[41]), (1, 2, 1), ships[owner])
                self.assertLessEqual(math.dist(ships[owner][:3], goal), 4200)
                balance = view[17]
                with socket.create_connection(endpoint, timeout=3) as observer:
                    other, _, _, _, _, _, _, story, *_, public, _ = send(observer, builder)
                    self.assertEqual((story[0], public[:3], public[7], public[13]), (22, (15, 15, 6), 0, 2))
                    self.assertEqual((field[12], public[12]), (0, 17))
                    for _ in range(12):
                        seq += 1
                        _, _, ships, view, *_, field, _ = send(peer, helper, seq, action=270, request=2)
                        if view[33] == 2:
                            break
                    self.assertEqual((view[34], ships[owner][15], ships[owner][20]), (0, 1, 0))
                    self.assertEqual(ships[owner][:3], (189500, 178600, 35000))
                    self.assertGreater(ships[owner][21], 0)
                    for _ in range(12):
                        _, _, seen, *_ = wire.snapshot(observer)
                        if seen[owner][15] == 1:
                            break
                    self.assertEqual(seen[owner][:3], ships[owner][:3])
                    self.assertEqual(seen[other][15], 0)
                    for _ in range(5):
                        seq += 1
                        _, _, _, result, *_ = send(peer, helper, seq, action=270, request=3, life=0)
                    self.assertEqual(result[33], 2)  # Previous life was discarded.
            with authority(work) as (peer, _):
                owner, _, ships, view, *_, field, _ = send(peer, helper)
                self.assertEqual((ships[owner][15], view[17], field[7], field[13]), (0, balance, 1, 2))
                self.assertEqual(field[21:], (-1, 0, 0))
