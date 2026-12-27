"""Map conversion and wire-level tests for a disposable Dorbit flight server."""
import json
import os
from pathlib import Path
import socket
import struct
import tempfile
import unittest
from unittest.mock import patch

from Unreal import trial


class FlightPackageTest(unittest.TestCase):
    def test_pair_renders_only_the_player(self):
        for testing in (False, True):
            with self.subTest(testing=testing):
                folder = Path("Session")
                player = trial.pair_command("127.0.0.1:7777", folder, False, testing)
                wingman = trial.pair_command("127.0.0.1:7777", folder, True, testing)
                self.assertIn("-DorbitWingman", wingman)
                self.assertIn("-nullrhi", wingman)
                self.assertNotIn("-RenderOffscreen", wingman)
                self.assertNotIn("-nullrhi", player)
                self.assertIn(trial.PAIR_GRAPHICS, player)
                self.assertNotIn(trial.PAIR_GRAPHICS, wingman)
                self.assertIn("-ResX=1920", player)
                self.assertIn("-ResY=1080", player)
                self.assertEqual("-RenderOffscreen" in player, testing)
                self.assertEqual("-fullscreen" in player, not testing)
                self.assertIn(trial.REPO / "tools/background.py", wingman)
                for args in (player, wingman):
                    self.assertIn("-FlightServer=127.0.0.1:7777", args)
                    self.assertEqual("-DorbitPairTest" in args, testing)
                self.assertFalse(any(str(arg).startswith("-PairCapture=") for arg in wingman))

    def test_map_uses_same_centimetres_and_departure_as_the_client(self):
        station = [{"position": [1, 2, 3], "size": [4, 5, 6]}]
        sector = {"boxes": [{"position": [0, 0, 45], "size": [10, 11, 12]}],
                  "spheres": [{"position": [10, 20, 40], "radius": 4}],
                  "groups": [{"kind": "belt"}, {"kind": "physical", "instances": [[1, 2, 3]], "radii": [8]}]}
        with tempfile.TemporaryDirectory() as root:
            path = Path(root)
            (path / "sector").mkdir()
            (path / "sector/outpost-01-collision.json").write_text(json.dumps(station))
            (path / "map1.json").write_text(json.dumps(sector))
            (path / "Server").mkdir()
            with patch.object(trial, "SCENE", path), patch.object(trial, "PROJECT", path):
                trial.server_map()
            self.assertEqual((path / "Server/map1.colliders").read_text().splitlines(), [
                "MapOne1 4", "4200 -3700 -600 300 200 250 0", "0 0 0 600 500 550 0",
                "500 1000 2000 0 0 0 400", "4200 100 200 0 0 0 800"])
        sector["groups"][1]["radii"] = []
        with self.assertRaises(ValueError):
            list(trial.map_colliders(station, sector))

    def test_package_needs_bootstrap_binary_and_cooked_data(self):
        with tempfile.TemporaryDirectory() as root, patch.object(trial, "WINDOWS", Path(root)):
            for name in ("Dorbit.exe", "Dorbit/Binaries/Win64/Dorbit.exe", "Dorbit/Content/Paks/Dorbit-Windows.pak",
                         "Dorbit/Content/Paks/Dorbit-Windows.utoc", "Dorbit/Content/Paks/Dorbit-Windows.ucas"):
                with self.assertRaises(SystemExit):
                    trial.require_package()
                path = Path(root) / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(b"content")
            trial.require_package()


VERSION = 0x03425244
INPUT = struct.Struct("<IIbbbBffII")
SHIP = struct.Struct("<I10f8I")
ENCOUNTER = struct.Struct("<13f17I")


def command(*args, fire=0, encounter=0, life=0):
    return INPUT.pack(*args) + struct.pack("<III", fire, encounter, life)



ENDPOINT = os.getenv("DORBIT_TEST_ENDPOINT")


@unittest.skipUnless(ENDPOINT, "Set DORBIT_TEST_ENDPOINT to an empty development server's IPv4:port")
class FlightServerTest(unittest.TestCase):
    def connect(self):
        host, port = ENDPOINT.split(":")
        peer = socket.create_connection((host, int(port)), timeout=4)
        self.addCleanup(peer.close)
        return peer

    def read(self, peer):
        packet = bytearray()
        length = 12 + SHIP.size * 10 + ENCOUNTER.size
        while len(packet) < length:
            part = peer.recv(length - len(packet))
            self.assertTrue(part, "Connection closed early")
            packet.extend(part)
        version, owner, self.ack = struct.unpack_from("<III", packet)
        self.assertEqual(version, VERSION)
        ships = {record[0]: record[1:] for record in SHIP.iter_unpack(packet[12:-ENCOUNTER.size]) if record[0]}
        self.fight = ENCOUNTER.unpack_from(packet, 12 + SHIP.size * 10)
        self.assertIn(owner, ships)
        return owner, ships

    def test_bad_commands_close_only_the_sender(self):
        good = self.connect()
        good.sendall(command(VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
        owner, _ = self.read(good)
        for bad in ((0, 0, 0, 0, 0, 0, 0), (VERSION, 2, 0, 0, 0, 0, 0),
                    (VERSION, 0, 0, 0, 1, float("nan"), 0)):
            with self.connect() as peer:
                peer.sendall(command(bad[0], 1, *bad[1:], 0, 0))
                self.assertEqual(peer.recv(1), b"")
            self.assertEqual(self.read(good)[0], owner)

    def test_fragmented_input_motion_timeout_and_disconnect(self):
        first, second = self.connect(), self.connect()
        sample = command(VERSION, 1, 1, 0, 0, 1, 0, 0, 0, 0)
        first.sendall(sample[:7])
        second.sendall(command(VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
        observer, ships = self.read(second)
        self.assertEqual(set(ships), {observer})
        first.sendall(sample[7:])
        pilot, ships = self.read(first)
        self.assertNotEqual(pilot, observer)
        self.assertEqual(set(ships), {pilot, observer})
        self.assertEqual(self.ack, 1)
        ticks = round(ships[pilot][5] * 60 / 4000)
        self.assertIn(ticks, (1, 2, 3))
        self.assertAlmostEqual(ships[pilot][8], 100 - ticks * 28 / 60, places=3)
        start = ships[pilot][0]
        for _ in range(26):
            _, ships = self.read(second)
        self.assertGreater(ships[pilot][0], start)
        self.assertEqual(ships[pilot][5], 0)
        first.close()
        for _ in range(12):
            _, ships = self.read(second)
            if pilot not in ships:
                break
        self.assertEqual(set(ships), {observer})

    def test_turn_budget_sequence_and_rejoin(self):
        for attempt in range(2):
            with self.connect() as peer:
                peer.sendall(command(VERSION, 1, 1, 0, 0, 0, 160, 60, 0, 1))
                pilot, ships = self.read(peer)
                if attempt:
                    self.assertNotEqual(pilot, previous)
                previous = pilot
                state = ships[pilot]
                self.assertEqual(self.ack, 1)
                self.assertLessEqual(state[3] ** 2 + state[4] ** 2, 72.01 ** 2)
                self.assertIn(state[14], (148, 149, 150))
                self.assertLess(state[8], 76)
                peer.sendall(command(VERSION, 1, 1, 0, 0, 0, 160, 60, 0, 1))
                for _ in range(12):
                    if not peer.recv(4096):
                        break
                else:
                    self.fail("Duplicate input did not close the session")

    def test_batched_inputs_are_consumed_at_most_once_per_tick(self):
        peer = self.connect()
        peer.sendall(b"".join(command(VERSION, i, 1, 0, 0, 1, 0, 0, 0, 0) for i in range(1, 13)))
        for _ in range(4):
            pilot, ships = self.read(peer)
            self.assertAlmostEqual(ships[pilot][5], self.ack * 4000 / 60, places=2)
        self.assertGreaterEqual(self.ack, 10)

    def test_cruise_into_launch_corridor_station_box(self):
        peer = self.connect()
        for sequence in range(1, 202, 3):
            peer.sendall(b"".join(command(VERSION, i, 1, 0, 0, 0, 0, 0, 1, 0)
                                  for i in range(sequence, sequence + 3)))
            pilot, ships = self.read(peer)
        self.assertAlmostEqual(ships[pilot][0], 30828.9, places=1)
        self.assertAlmostEqual(ships[pilot][5], 0, places=2)

    def test_two_pilots_share_one_kill(self):
        pilots = [self.connect(), self.connect()]
        for peer in pilots:
            peer.sendall(command(VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
            self.read(peer)
        encounter = self.fight[13]
        # A stale toggle cannot hit or spend ammunition on a different life.
        for peer in pilots:
            peer.sendall(command(VERSION, 2, 0, 0, 0, 0, 0, 0, 0, 0, fire=1, encounter=encounter + 1))
            self.read(peer)
            self.assertEqual(self.fight[15], 0)
        # Leave the 75 m station-protection radius before firing.
        for sequence in range(3, 273, 3):
            for peer in pilots:
                peer.sendall(b"".join(command(VERSION, i, int(i < 213), 0, 0, 0, 0, 0, 0, 0)
                                      for i in range(sequence, sequence + 3)))
                self.read(peer)
        for sequence in range(273, 513, 3):
            views = []
            for peer in pilots:
                peer.sendall(b"".join(command(VERSION, i, 0, 0, 0, 0, 0, 0, 0, 0, fire=1, encounter=encounter)
                                      for i in range(sequence, sequence + 3)))
                self.read(peer)
                views.append(self.fight)
            if all(v[19] for v in views):
                break
        self.assertTrue(any(v[12] < 116000 for v in views))
        for v in views:
            self.assertEqual(v[10], 0)
            self.assertEqual(v[16:18], (1, 750))
            self.assertEqual(v[21], 100 - 4 * v[15])
            self.assertGreater(v[24], 0)
        self.assertEqual(sum(v[15] for v in views), 12)
        for _ in range(6):
            for peer in pilots:
                self.read(peer)
                self.assertEqual(self.fight[16:18], (1, 750))
