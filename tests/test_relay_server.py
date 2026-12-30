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
    def test_bulk_order_lost_reply_and_restart(self):
        with tempfile.TemporaryDirectory() as work:
            (Path(work) / "profiles" / "automation-only").mkdir(parents=True)
            key = os.urandom(16)
            with authority(work) as (peer, _):
                # Buy four Vector I units. Wait only for the input acknowledgement,
                # then discard the order result and shut down the authority.
                peer.sendall(wire.command(key, wire.VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0,
                                          action=123, request=1, transaction=1, batches=4))
                with peer.makefile("rb") as reply:
                    version, _, ack = wire.HEADER.unpack(reply.read(wire.HEADER.size))
                self.assertEqual((version, ack), (wire.VERSION, 1))

            with authority(work) as (peer, _):
                # A resubmission with a different quantity still names the
                # committed revision. Neither buy again nor change the order.
                owner, _, ships, view, *_ = send(peer, key, action=123, request=1, transaction=1, batches=2)
                self.assertEqual((view[17], view[32:35], view[199]), (10000, (1, 1, 1), 4))
                self.assertEqual((view[206:212], ships[owner][19]), ((0, 13, 14, 14, 14, 14), 4100))
                for _ in range(3):
                    wire.snapshot(peer)
                # Fit one copy in slot three and retain three in storage.
                _, _, ships, view, *_ = send(peer, key, 2, action=165, request=2, transaction=2)
                for _ in range(12):
                    if view[33] == 2:
                        break
                    _, _, ships, view, *_ = wire.snapshot(peer)
                self.assertEqual((view[32:35], ships[owner][19]), ((2, 2, 0), 4300))

            with authority(work) as (peer, _):
                owner, _, ships, view, *_ = send(peer, key)
                self.assertEqual((view[17], view[32], view[199]), (10000, 2, 4))
                self.assertEqual((view[206:212], ships[owner][19]), ((0, 13, 7, 14, 14, 14), 4300))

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
            self.assertEqual(path.stat().st_size, 5532)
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
                # Store the enabled Pulse I Quartermaster, leaving Regulator fitted.
                send(peer, key, 2, action=590, request=1, transaction=7)
                for _ in range(12):
                    _, _, _, view, *_, utilities, stored = wire.snapshot(peer, utilities=True, controllers=True)
                    if view[33] == 1:
                        break
                self.assertEqual(view[32:35], (7, 1, 0))
                self.assertEqual(utilities[8:12], (8, 0, 8, 0))
                self.assertEqual(stored, (0, 1, 0, 0, 0, 0, 0))
            with authority(work) as (peer, _):
                # A default copy cannot stand in for the configured one.
                for sequence, action in enumerate((611, 614), 1):
                    peer.sendall(wire.command(key, wire.VERSION, sequence, 0, 0, 0, 0, 0, 0, 0, 0,
                                              action=action, request=sequence, transaction=8))
                    for _ in range(12):
                        _, _, _, view, *_, utilities, stored = wire.snapshot(peer, utilities=True, controllers=True)
                        if view[33] == sequence:
                            break
                    if sequence == 1:
                        self.assertEqual(view[32:35], (7, 1, 39))  # MissingExtra
                        self.assertEqual(stored, (0, 1, 0, 0, 0, 0, 0))
                        for _ in range(3):
                            wire.snapshot(peer)
                self.assertEqual(view[32:35], (8, 2, 0))
                self.assertEqual(utilities[8:12], (12, 0, 12, 0))
                self.assertEqual(stored, (0,) * 7)

    def test_overlapping_kite_and_rook(self):
        with tempfile.TemporaryDirectory() as work:
            profiles = Path(work) / "profiles"
            (profiles / "automation-only").mkdir(parents=True)
            key = os.urandom(16)
            with authority(work) as (peer, _):
                send(peer, key)
            # Fund only this stopped, disposable store. Buy, fit, load and
            # fire through the same protocol as a connected flight.
            path, = profiles.glob("*.profile")
            data = bytearray(path.read_bytes())
            self.assertEqual((len(data), struct.unpack_from("<I", data, 4)[0]), (5532, 22))
            struct.pack_into("<I", data, 12, 650000)
            digest = 2166136261
            for byte in data[:-4]:
                digest = ((digest ^ byte) * 16777619) & 0xffffffff
            struct.pack_into("<I", data, len(data) - 4, digest)
            path.write_bytes(data)

            with authority(work) as (peer, _):
                # Rook I, fit Rook I, 100 Rook S rounds.
                for seq, action in enumerate((18, 20, 16), 1):
                    _, _, _, view, contacts, *_ = send(peer, key, seq, action=action, request=seq, transaction=seq)
                    for _ in range(10):
                        if view[33] == seq:
                            break
                        view = wire.snapshot(peer)[3]
                    self.assertEqual(view[32:35], (seq, seq, 0))
                    wire.snapshot(peer)
                    wire.snapshot(peer)  # Six ticks between station orders.
                self.assertEqual((view[17], view[45], view[49], view[55]), (0, 100, 100, 3))

                # Pass to starboard of the tower and load during the flight.
                # Brake out of cruise early, then coast into range of both Scouts.
                x = 0
                for _ in range(200):
                    peer.sendall(b"".join(wire.command(
                        key, wire.VERSION, seq + i, int(x < 45000), 0, 0, 0, 11, 6, int(x < 25000), 0,
                        weapon=5, press=1, rocket_target=3, rocket_life=contacts[2][10]) for i in (1, 2, 3)))
                    seq += 3
                    owner, _, ships, view, contacts, *_ = wire.snapshot(peer)
                    ship = ships[owner]
                    x = ship[0]
                    if x >= 45000 and math.hypot(*ship[5:8]) < 1 and view[56] == 3:
                        break
                else:
                    self.fail(f"Failed to reach firing position with a loaded rack: {ship}, {view[55:60]}")
                self.assertEqual((view[49], view[55:60]), (100, (3, 3, 0, 4, 1)))
                first, second = contacts[1:3]
                for scout in (first, second):
                    self.assertLess(math.dist(ship[:3], scout[:3]), 31000)

                # Two presses in order, without waiting a round trip between launches.
                peer.sendall(b"".join(wire.command(
                    key, wire.VERSION, seq + i, 0, 0, 0, 0, 11, 6, 0, 0, weapon=weapon,
                    press=i + 1, rocket_target=target, rocket_life=life)
                    for i, weapon, target, life in ((1, 1, 2, first[10]), (2, 5, 3, second[10]))))
                for _ in range(10):
                    _, _, _, view, contacts, targets, *_, shots = wire.snapshot(peer, projectiles=True)
                    if view[59] == 3:
                        break
                self.assertEqual((view[45], view[49], view[56], view[59], view[62:64]), (99, 97, 0, 3, (4, 1)))
                self.assertEqual(targets[2:], (3, second[10]))
                self.assertEqual(view[64:67], shots[-1][:3])
                expected = [(2, first[10], 0, 1)] + [(3, second[10], i, 3) for i in range(3)]
                self.assertEqual([s[3:5] + s[6:] for s in shots], expected)
                self.assertGreater(shots[0][5], shots[1][5])
                self.assertEqual(len({s[5] for s in shots[1:]}), 1)
                self.assertEqual(len({s[:3] for s in shots}), 4)

                # Each path advances by its own speed and heads toward its
                # original contact, even though the newest lock is Scout 03.
                _, _, _, _, contacts, *_, later = wire.snapshot(peer, projectiles=True)
                self.assertEqual([s[3:5] + s[6:] for s in later], expected)
                for previous, shot, speed in zip(shots, later, (15000, 17000, 17000, 17000)):
                    ticks = shot[5] - previous[5]
                    self.assertGreater(ticks, 0)
                    self.assertAlmostEqual(math.dist(previous[:3], shot[:3]), speed * ticks / 60, delta=1.)
                    goal = contacts[shot[3] - 1][:3]
                    self.assertLess(math.dist(shot[:3], goal), math.dist(previous[:3], goal))
            with authority(work) as (peer, _):
                view = send(peer, key)[3]
                self.assertEqual((view[45], view[49], view[56], view[62]), (99, 97, 0, 0))

    def test_vashar_rejoin_and_exhaustion(self):
        # A stopped synthetic profile supplies just one assembly. Fly to
        # the portal and re-enter with normal inputs on each fresh socket.
        with tempfile.TemporaryDirectory() as work:
            profiles = Path(work) / "profiles"
            (profiles / "automation-only").mkdir(parents=True)
            key = os.urandom(16)
            with authority(work) as (peer, _):
                send(peer, key)
            path, = profiles.glob("*.profile")
            data = bytearray(path.read_bytes())
            self.assertEqual((len(data), data[:8]), (5532, b"DBRP\x16\0\0\0"))
            struct.pack_into("<I", data, 3412, 20)  # v22 Vashar parts
            digest = 2166136261
            for byte in data[:-4]:
                digest = ((digest ^ byte) * 16777619) & 0xffffffff
            struct.pack_into("<I", data, len(data) - 4, digest)
            path.write_bytes(data)

            deadline = time.monotonic() + 75
            portal = (34500, 32000, 4000)

            def fly(peer, lives):
                order = dict(action=533, request=1, transaction=1) if lives == 3 else {}
                owner, _, ships, view, _, _, _, _, _, gate, *_ = send(peer, key, **order)
                ship = ships[owner]
                self.assertEqual((ship[20], ship[15], ship[21]), (0, 0, 0))
                self.assertEqual((view[32], gate[:9]), (1, (0,) * 9))
                self.assertEqual((gate[9], gate[12], gate[15], gate[16]), (4, 0, lives, int(lives < 3)))
                x, y, z = (p - q for p, q in zip(portal, ship))
                yaw = math.degrees(math.atan2(y, x))
                pitch = math.degrees(math.atan2(z, math.hypot(x, y)))
                sequence = 1
                for _ in range(480):
                    home = ship[20] == 0
                    jumping = home and math.dist(ship[:3], portal) < 4000
                    jump = dict(action=270, request=2, batches=5) if jumping else {}
                    peer.sendall(b"".join(wire.command(
                        key, wire.VERSION, sequence + i, int(home), 0, 0, 0, yaw, pitch, int(home), 0,
                        life=ship[15], **jump) for i in (1, 2, 3)))
                    sequence += 3
                    _, _, ships, view, contacts, _, _, _, _, gate, *_, drops = wire.snapshot(peer, deadline, drops=True)
                    ship = ships[owner]
                    if ship[20] == 4 and gate[10] == 2:
                        self.assertEqual((ship[15], view[32:35]), (1, (1, 2, 0)))
                        self.assertEqual((gate[12:14], gate[15:17]), ((1, 1), (lives, 1)))
                        self.assertEqual((len(contacts), drops[-1]), (13, 0))
                        self.assertTrue(any(unit[7] > 0 for unit in contacts))
                        break
                else:
                    self.fail(f"Vashar combat not reached: ship={ship}, gate={gate}")
                # Wait for the authority to release this pilot before login.
                peer.shutdown(socket.SHUT_WR)
                while peer.recv(8192):
                    self.assertLess(time.monotonic(), deadline)

            with authority(work) as (peer, endpoint):
                fly(peer, 3)
                # Reuse the previous berth with a different pilot. Remaining
                # lives follow the participant even if the socket slot changes.
                with socket.create_connection(endpoint, timeout=3) as witness:
                    other = send(witness, os.urandom(16))[9]
                    self.assertEqual((other[9:11], other[12], other[15:17]), ((4, 2), 0, (3, 0)))
                    with socket.create_connection(endpoint, timeout=3) as returning:
                        fly(returning, 2)
                with socket.create_connection(endpoint, timeout=3) as returning:
                    fly(returning, 1)
                with socket.create_connection(endpoint, timeout=3) as home:
                    home.sendall(wire.command(key, wire.VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
                    owner, _, ships, view, _, _, _, _, _, gate, *_, drops = wire.snapshot(home, deadline, drops=True)
                    self.assertEqual((ships[owner][20], view[32], gate, drops), (0, 1, (0,) * 18, (0,) * 20 + (2,)))

            # The run and closure notice are transient, the spent parts are durable.
            with authority(work) as (peer, _):
                peer.sendall(wire.command(key, wire.VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0,
                                          action=533, request=1, transaction=1))
                owner, _, ships, view, _, _, _, _, _, gate, *_, drops = wire.snapshot(peer, deadline, drops=True)
                self.assertEqual((ships[owner][20], view[32:35], gate, drops),
                                 (0, (1, 1, 1), (0,) * 18, (0,) * 21))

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
            self.assertEqual((len(data), struct.unpack_from("<I", data, 4)[0]), (5532, 22))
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
