"""Map conversion and wire-level tests for a disposable Dorbit flight server."""
import json
import math
import os
from pathlib import Path
import socket
import tempfile
import time
import unittest
from unittest.mock import patch

from Unreal import flight_wire, trial
from Unreal.flight_wire import VERSION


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


ENDPOINT = os.getenv("DORBIT_TEST_ENDPOINT")


@unittest.skipUnless(ENDPOINT, "Set DORBIT_TEST_ENDPOINT to an empty development server's IPv4:port")
class FlightServerTest(unittest.TestCase):
    def setUp(self):
        self.keys = {}

    def command(self, peer, *args, **kwargs):
        return flight_wire.command(self.keys[peer], *args, **kwargs)

    def connect(self, key=None):
        host, port = ENDPOINT.split(":")
        peer = socket.create_connection((host, int(port)), timeout=4)
        self.addCleanup(peer.close)
        self.keys[peer] = key or os.urandom(16)
        return peer

    def read(self, peer):
        owner, self.ack, ships, view, self.contacts, self.targets = flight_wire.snapshot(peer)
        # Per collector: two queues, twelve activation times, count and kind mask.
        self.collectors = [view[i:i + 16] for i in (125, 141, 157)]
        self.boosts = [view[i:i + 3] for i in range(len(view) - 12, len(view), 3)]
        self.fight = view[:125] + view[173:-12]
        self.assertEqual([unit[8:10] for unit in self.contacts], [(1, 0), (2, 1), (3, 1), (4, 0), (5, 2)])
        return owner, ships

    def test_bad_commands_close_only_the_sender(self):
        good = self.connect()
        good.sendall(self.command(good, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
        owner, _ = self.read(good)
        for bad in ((0, 0, 0, 0, 0, 0, 0), (VERSION, 2, 0, 0, 0, 0, 0),
                    (VERSION, 0, 0, 0, 1, float("nan"), 0)):
            with self.connect() as peer:
                peer.sendall(self.command(peer, bad[0], 1, *bad[1:], 0, 0))
                self.assertEqual(peer.recv(1), b"")
            self.assertEqual(self.read(good)[0], owner)

    def test_invalid_loadout_commands_do_not_touch_another_pilot(self):
        with self.connect() as control:
            control.sendall(self.command(control, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
            pilot, _ = self.read(control)
            for args in (dict(target=6), dict(rocket_target=6),
                         dict(manifest=(1,) * 8), dict(pulse=4), dict(weapon=10, press=1), dict(batches=0), dict(batches=10001), dict(weapon=1),
                         dict(action=253, request=1, transaction=1, batches=1000001),
                         dict(action=259, request=1, transaction=1),
                         dict(action=260, request=1, transaction=1, manifest=(2,) + (0,) * 7),
                         dict(action=261, request=1, transaction=1, manifest=(1,) * 8),
                         dict(action=262, request=1, transaction=1),
                         dict(action=265, request=1, transaction=1, manifest=(1,) * 8),
                         dict(action=269, request=1, transaction=1, batches=2, manifest=(1,) + (0,) * 7),
                         dict(action=270, request=1, transaction=1),
                         dict(weapon=1, press=1, action=10, request=1, transaction=1)):
                with self.connect() as peer:
                    peer.sendall(self.command(peer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0, **args))
                    self.assertEqual(peer.recv(1), b"")
                self.assertEqual(self.read(control)[0], pilot)
                self.assertEqual(self.fight[45], 100)

    def test_fragmented_input_motion_timeout_and_disconnect(self):
        first, second = self.connect(), self.connect()
        sample = self.command(first, VERSION, 1, 1, 0, 0, 1, 0, 0, 0, 0)
        first.sendall(sample[:7])
        second.sendall(self.command(second, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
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
                peer.sendall(self.command(peer, VERSION, 1, 1, 0, 0, 0, 160, 60, 0, 1))
                pilot, ships = self.read(peer)
                if attempt:
                    self.assertNotEqual(pilot, previous)
                previous = pilot
                state = ships[pilot]
                self.assertEqual(self.ack, 1)
                self.assertLessEqual(state[3] ** 2 + state[4] ** 2, 72.01 ** 2)
                self.assertIn(state[14], (148, 149, 150))
                self.assertLess(state[8], 76)
                peer.sendall(self.command(peer, VERSION, 1, 1, 0, 0, 0, 160, 60, 0, 1))
                for _ in range(12):
                    if not peer.recv(4096):
                        break
                else:
                    self.fail("Duplicate input did not close the session")

    def test_batched_inputs_are_consumed_at_most_once_per_tick(self):
        peer = self.connect()
        peer.sendall(b"".join(self.command(peer, VERSION, i, 1, 0, 0, 1, 0, 0, 0, 0) for i in range(1, 13)))
        for _ in range(4):
            pilot, ships = self.read(peer)
            self.assertAlmostEqual(ships[pilot][5], self.ack * 4000 / 60, places=2)
        self.assertGreaterEqual(self.ack, 10)

    def test_cruise_into_launch_corridor_station_box(self):
        peer = self.connect()
        for sequence in range(1, 202, 3):
            peer.sendall(b"".join(self.command(peer, VERSION, i, 1, 0, 0, 0, 0, 0, 1, 0)
                                  for i in range(sequence, sequence + 3)))
            pilot, ships = self.read(peer)
        self.assertAlmostEqual(ships[pilot][0], 30828.9, places=1)
        self.assertAlmostEqual(ships[pilot][5], 0, places=2)

    def test_ten_pilots_move_with_private_inventories(self):
        peers = [self.connect() for _ in range(10)]
        ids = set()
        for index, peer in enumerate(peers):
            # Alternating purchases must not leak into adjacent slots.
            buy = 4 if index % 2 else 0
            peer.sendall(self.command(peer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0,
                                      action=buy, request=1, transaction=1))
            ids.add(self.read(peer)[0])
        self.assertEqual(len(ids), 10)
        with self.connect() as excess:
            self.assertEqual(excess.recv(1), b"")
        for sequence in range(2, 92, 3):
            for peer in peers:
                peer.sendall(b"".join(self.command(peer, VERSION, j, 1, 0, 0, 0, 0, 0, 0, 0)
                                      for j in range(sequence, sequence + 3)))
            for index, peer in enumerate(peers):
                _, ships = self.read(peer)
                self.assertEqual(self.fight[17], 17990 if index % 2 else 18000)
                self.assertEqual(self.fight[21], 10100 if index % 2 else 10000)
                if sequence >= 80:
                    self.assertEqual(set(ships), ids)
                    self.assertTrue(all(state[0] > 500 for state in ships.values()))

        # The listener accepts before consuming each tick's disconnects.
        # Wait for the authority to release every slot before another join.
        for peer in peers:
            peer.shutdown(socket.SHUT_WR)
        for peer in peers:
            while peer.recv(4096):
                pass

    def test_two_pilots_share_one_kill(self):
        pilots = [self.connect(), self.connect()]
        for peer in pilots:
            peer.sendall(self.command(peer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
            self.read(peer)
        encounter = self.fight[13]
        # A stale toggle cannot hit or spend ammunition on a different life.
        for peer in pilots:
            peer.sendall(self.command(peer, VERSION, 2, 0, 0, 0, 0, 0, 0, 0, 0, fire=1, encounter=encounter + 1))
            self.read(peer)
            self.assertEqual(self.fight[15], 0)
        # Leave the 120 m station-protection radius before firing.
        # Equip the second Tern at launch, then attack with two Pulse I lasers per pilot.
        for action in (2, 3):
            for peer in pilots:
                peer.sendall(self.command(peer, VERSION, action + 1, 0, 0, 0, 0, 0, 0, 0, 0,
                                          action=action, request=action-1, transaction=action-1))
            for peer in pilots:
                for _ in range(6):
                    self.read(peer)
                self.assertEqual(self.fight[32], action-1)
        # Only the first pilot accepted a hunt. Its run is private and
        # must advance even if the second pilot landed the final shot.
        for peer in pilots:
            peer.sendall(self.command(peer, VERSION, 5, 0, 0, 0, 0, 0, 0, 0, 0,
                                      action=8 if peer is pilots[0] else 0, request=3, transaction=3))
        for peer in pilots:
            for _ in range(5):
                self.read(peer)
            self.assertEqual(self.fight[36], 3 if peer is pilots[0] else 0)
        for sequence in range(6, 276, 3):
            for peer in pilots:
                peer.sendall(b"".join(self.command(peer, VERSION, i, int(i < 260), 0, 0, 0, 0, 0, 0, 0)
                                      for i in range(sequence, sequence + 3)))
                self.read(peer)
        for sequence in range(276, 1086, 3):
            views = []
            for peer in pilots:
                peer.sendall(b"".join(self.command(peer, VERSION, i, 0, 0, 0, 0, 0, 0, 0, 0, fire=1, encounter=encounter)
                                      for i in range(sequence, sequence + 3)))
                self.read(peer)
                views.append(self.fight)
            if all(v[19] for v in views):
                break
        self.assertTrue(any(v[12] < 116000 for v in views))
        for v in views:
            self.assertEqual(v[10], 0)
            self.assertEqual(v[16:18], (1, 8750))
            self.assertEqual(v[21], 10000 - 2 * v[15])
            self.assertGreater(v[24], 0)
        self.assertEqual(sum(v[15] for v in views), 47)
        self.assertEqual(views[0][36:42], (3, 1, 2, 4500, 2, 0))
        self.assertEqual(views[1][36:42], (0,) * 6)
        for _ in range(6):
            for peer in pilots:
                self.read(peer)
                self.assertEqual(self.fight[16:18], (1, 8750))

        # Only one pilot flies to the shared box. Reload its exact value after
        # reconnect, dock, sell and replay the sale without a second payout.
        peer = pilots[0]
        key = self.keys[peer]
        drop = views[0][3:6]
        units = views[0][24]
        owner, ships = self.read(peer)
        for i in range(sequence + 3, sequence + 363, 3):
            dx, dy, dz = (a - b for a, b in zip(drop, ships[owner][:3]))
            yaw = math.degrees(math.atan2(dy, dx))
            pitch = max(-80, min(80, math.degrees(math.atan2(dz, math.hypot(dx, dy)))))
            peer.sendall(b"".join(self.command(peer, VERSION, j, 1, 0, 0, 0, yaw, pitch, 0, 0)
                                  for j in range(i, i + 3)))
            _, ships = self.read(peer)
            if self.fight[23]:
                break
        self.assertEqual(self.fight[23:25], (units, 0))
        sale = self.fight[31]
        self.assertGreaterEqual(sale, 700)
        peer.shutdown(socket.SHUT_WR)
        while peer.recv(4096):
            pass
        with self.connect(key) as resumed:
            resumed.sendall(self.command(resumed, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0, action=5, request=1))
            for _ in range(5):
                pilot, ships = self.read(resumed)
            self.assertEqual(ships[pilot][18], 1)
            self.assertEqual(self.fight[36:42], (3, 1, 2, 4500, 2, 0))
            self.assertEqual((self.fight[23], self.fight[31], self.fight[21]), (units, sale, views[0][21]))
            # Spend one Emberglass and one Jadesteel on independent groups.
            # Only the owner sees the reserves. The clock runs while docked.
            engine = (0, 0, 0, 0, 1, 0, 0, 0)
            for i, action, order in [(2, 262, 4), (3, 265, 5)]:
                resumed.sendall(self.command(resumed, VERSION, i, 0, 0, 0, 0, 0, 0, 0, 0,
                                             action=action, request=i, transaction=order, life=1,
                                             manifest=engine if action == 265 else (0, 0, 0, 1, 0, 0, 0, 0)))
                for _ in range(5):
                    _, ships = self.read(resumed)
                self.assertEqual(self.fight[32:35], (order, i, 0))
            self.assertEqual(self.boosts[:3], [(3, 10, 0), (0,) * 3, (0,) * 3])
            self.assertEqual(self.boosts[3][:2], (4, 600))
            self.assertEqual(ships[pilot][19], 4510)
            elapsed = self.boosts[3][2]
            self.read(resumed)
            self.assertEqual(self.boosts[3][2], elapsed + 3)
            with self.connect() as observer:
                observer.sendall(self.command(observer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
                self.read(observer)
                self.assertEqual(self.boosts, [(0,) * 3] * 4)
            self.read(resumed)
            units -= 2
            sale -= 240
            # Sell one Cinderite, the rest of that type, then the remaining hold.
            # Replaying each sale must leave all counters and credits unchanged.
            ore = self.fight[183:]
            one = (1,) + (0,) * 7
            for i, action, order, sold, gain in [
                (4, 259, 6, 1, 10), (5, 259, 6, 1, 10),
                (6, 260, 7, ore[0], ore[0] * 10), (7, 260, 7, ore[0], ore[0] * 10),
                (8, 1, 8, units, sale), (9, 1, 8, units, sale),
            ]:
                resumed.sendall(self.command(resumed, VERSION, i, 0, 0, 0, 0, 0, 0, 0, 0,
                                             action=action, request=i, transaction=order, life=1,
                                             manifest=one if action != 1 else (0,) * 8))
                for _ in range(5):
                    self.read(resumed)
                self.assertEqual((self.fight[17], self.fight[23], self.fight[32]), (8750 + gain, units - sold, order))
                self.assertEqual(self.fight[31], sale - gain)
                self.assertEqual(self.fight[183:], (ore[0] - sold,) + ore[1:] if action != 1 else (0,) * 8)
                self.assertEqual(self.fight[34], i % 2)  # Ok, then Duplicate
            before = self.boosts[3]
            resumed.shutdown(socket.SHUT_WR)
            while resumed.recv(4096):
                pass
        with self.connect(key) as retry:
            retry.sendall(self.command(retry, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0,
                                       action=265, request=1, transaction=5, manifest=engine))
            pilot, ships = self.read(retry)
            self.assertEqual(self.fight[32:35], (8, 1, 1))
            self.assertEqual(self.boosts[0], (3, 10, 0))
            self.assertEqual(ships[pilot][19], 4510)
            self.assertLess(self.boosts[3][1] * 60 - self.boosts[3][2], before[1] * 60 - before[2])

    def test_profile_requires_one_nonzero_stable_key(self):
        owner = self.connect()
        owner.sendall(self.command(owner, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
        pilot, _ = self.read(owner)
        for key in (bytes(16), self.keys[owner]):
            with self.connect(key) as other:
                other.sendall(self.command(other, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
                self.assertEqual(other.recv(1), b"")
            self.assertEqual(self.read(owner)[0], pilot)
        self.keys[owner] = os.urandom(16)
        owner.sendall(self.command(owner, VERSION, 2, 0, 0, 0, 0, 0, 0, 0, 0))
        for _ in range(12):
            if not owner.recv(4096):
                break
        else:
            self.fail("Changing identity during a session did not close the socket")

    def test_purchase_committed_before_lost_reply(self):
        key = os.urandom(16)
        with self.connect(key) as peer:
            peer.sendall(self.command(peer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0, action=2, request=1, transaction=1))
            time.sleep(.3)  # Let the server commit. Discard its reply without interpreting it.
            peer.shutdown(socket.SHUT_WR)
            while peer.recv(4096):
                pass
        with self.connect(key) as peer:
            peer.sendall(self.command(peer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
            self.read(peer)
            self.assertEqual((self.fight[17], self.fight[30], self.fight[32]), (8000, 1, 1))
            peer.sendall(self.command(peer, VERSION, 2, 0, 0, 0, 0, 0, 0, 0, 0, action=2, request=1, transaction=1))
            for _ in range(5):
                self.read(peer)
            self.assertEqual((self.fight[17], self.fight[30], self.fight[32], self.fight[34]), (8000, 1, 1, 1))

    def test_repair_needs_undocked_ship_and_debits_once(self):
        with self.connect() as peer:
            for i, (action, life, expected) in enumerate(((5, 0, 0), (7, 1, 19), (6, 1, 0),
                                                          (7, 2, 0), (7, 2, 1)), 1):
                peer.sendall(self.command(peer, VERSION, i, 0, 0, 0, 0, 0, 0, 0, 0,
                                          action=action, request=i, life=life, transaction=1))
                for _ in range(5):
                    self.read(peer)
                self.assertEqual(self.fight[34], expected)
                self.assertEqual(self.fight[17], 18000)  # No fee at full hull.
                self.assertEqual(self.fight[32], int(i >= 4))
                self.assertEqual(self.fight[35], 0)

    def test_armory_purchase_and_protection(self):
        with self.connect() as peer:
            for i, action in enumerate((10, 11, 12), 1):
                peer.sendall(self.command(peer, VERSION, i, 0, 0, 0, 0, 0, 0, 0, 0,
                                          action=action, request=i, transaction=i))
                for _ in range(5):
                    self.read(peer)
            self.assertEqual(self.fight[17], 7850)
            self.assertEqual(self.fight[42:51], (100, 100, 0, 200, 0, 0, 0, 0, 0))
            peer.sendall(self.command(peer, VERSION, 4, 0, 0, 0, 0, 0, 0, 0, 0,
                                      weapon=1, press=1, encounter=self.fight[13]))
            for _ in range(4):
                self.read(peer)
            self.assertEqual((self.fight[45], self.fight[59], self.fight[63]), (200, 1, 8))
            peer.sendall(self.command(peer, VERSION, 5, 0, 0, 0, 0, 0, 0, 0, 0, weapon=5, press=2))
            for _ in range(4):
                self.read(peer)
            self.assertEqual((self.fight[59], self.fight[63]), (2, 4))

    def test_two_scouts_and_independent_rocket_lock(self):
        peers = [self.connect(), self.connect()]
        # Fly the same gap between the towers as the portable corridor case.
        for peer in peers:
            peer.sendall(self.command(peer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0,
                                      action=11, request=1, transaction=1))
            self.read(peer)
            self.assertEqual(self.fight[43], 100)
            self.assertEqual([unit[6:8] for unit in self.contacts[1:]], [
                (500, 1000), (500, 1000), (2000, 4000), (5000, 10000)])

        def fly(start, stop, combat=None):
            for seq in range(start, stop, 3):
                for i, peer in enumerate(peers):
                    kwargs = combat[i] if combat else {}
                    peer.sendall(b"".join(self.command(
                        peer, VERSION, j, int(j < 167), 0, 0, 0, -7 if j < 242 else 20,
                        8 if j < 242 else -8, int(j < 167), 0, **kwargs) for j in range(seq, seq + 3)))
                for peer in peers:
                    self.read(peer)

        fly(2, 272)
        lives = [unit[10] for unit in self.contacts[1:3]]
        stale = [dict(fire=1, pulse=2, target=i+2, encounter=life+1,
                      weapon=1, press=1, rocket_target=i+2, rocket_life=life+1)
                 for i, life in enumerate(lives)]
        fly(272, 287, stale)
        for peer in peers:
            self.read(peer)
            self.assertEqual(self.fight[15], 0)
            self.assertEqual((self.fight[43], self.fight[45], self.fight[59], self.fight[63]), (100, 100, 1, 6))

        # One laser hit on each Scout. Pilot one's rocket is already homing
        # on Scout 03 when both pilots focus their lasers on Scout 02.
        split = [dict(fire=1, pulse=2, target=i+2, encounter=life) for i, life in enumerate(lives)]
        split[0].update(weapon=1, press=2, rocket_target=3, rocket_life=lives[1])
        fly(287, 299, split)
        for i, peer in enumerate(peers):
            self.read(peer)
            self.assertEqual(self.targets[0], i+2)
            self.assertEqual(self.targets[2:], (3, lives[1]) if i == 0 else (0, 0))
            self.assertEqual([unit[6:8] for unit in self.contacts[1:3]], [(344, 961), (344, 961)])
            self.assertEqual(self.fight[45], 99 + i)

        shared = [dict(fire=1, pulse=2, target=2, encounter=lives[0])] * 2
        fly(299, 452, shared)
        total = 0
        for i, peer in enumerate(peers):
            self.read(peer)
            self.assertEqual(self.fight[16:18], (1, 18050))
            self.assertEqual(self.fight[43], 100 - self.fight[15])
            total += self.fight[15]
            self.assertEqual(self.fight[60] + self.fight[61], 1 - i)
            scout, other = self.contacts[1:3]
            self.assertGreater(scout[11], 0)
            self.assertEqual((scout[7], scout[15], other[11], other[15]), (0, 150, 0, 0))
            self.assertIn(scout[30], range(9, 17))
            self.assertGreater(other[7], 0)
        self.assertEqual(total, 9)  # Eight hits on Scout 02 and one on Scout 03.

    def test_zz_authority_debits_one_rocket_for_repeated_press(self):
        key = os.urandom(16)
        with self.connect(key) as peer:
            peer.sendall(self.command(peer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
            self.read(peer)
            for i in range(2, 932, 3):
                ready = i > 300 and not self.fight[19]
                peer.sendall(b"".join(self.command(peer, VERSION, j, int(j < 256), 0, 0, 0, 0, 0, 0, 0,
                                                   weapon=int(ready), press=1, encounter=self.fight[13])
                                      for j in range(i, i + 3)))
                self.read(peer)
                if self.fight[60] + self.fight[61] == 1 and not self.fight[53]:
                    break
            self.assertEqual(self.fight[45], 99)
            self.assertEqual(self.fight[59], 1)
            self.assertEqual(self.fight[60] + self.fight[61], 1)
            self.assertEqual(self.fight[62:64], (0, 1))
            peer.shutdown(socket.SHUT_WR)
            while peer.recv(4096):
                pass
        with self.connect(key) as peer:
            peer.sendall(self.command(peer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
            self.read(peer)
            self.assertEqual(self.fight[45], 99)
            self.assertEqual(self.fight[59:63], (0, 0, 0, 0))

    def test_batch_order_is_atomic(self):
        with self.connect() as peer:
            for i, count in enumerate([10000, 10, 10], 1):
                peer.sendall(self.command(peer, VERSION, i, 0, 0, 0, 0, 0, 0, 0, 0,
                                          action=10, request=i, transaction=1, batches=count))
                for _ in range(5):
                    self.read(peer)
                self.assertEqual(self.fight[34], [8, 0, 1][i - 1])
                self.assertEqual((self.fight[17], self.fight[42]), (18000, 0) if i == 1 else (17500, 1000))

    def test_foundry_shipment_survives_reconnect(self):
        key = os.urandom(16)
        ore = (25, 30, 45, 0, 0, 0, 0, 0)
        with self.connect(key) as peer:
            for i, action, order, result in [(1, 251, 1, 8), (2, 250, 1, 0), (3, 250, 1, 1), (4, 250, 2, 50)]:
                peer.sendall(self.command(peer, VERSION, i, 0, 0, 0, 0, 0, 0, 0, 0,
                                          action=action, request=i, transaction=order, manifest=ore))
                for _ in range(5):
                    self.read(peer)
                self.assertEqual(self.fight[34], result)
                self.assertEqual(self.fight[17], 18000)
                self.assertEqual(self.fight[172:180], ore if i > 1 else (0,) * 8)
            start, end = self.fight[181:183]
            self.assertEqual(end - start, 200)
            peer.shutdown(socket.SHUT_WR)
            while peer.recv(4096):
                pass
        with self.connect(key) as peer:
            peer.sendall(self.command(peer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0,
                                      action=252, request=1, transaction=2))
            self.read(peer)
            self.assertEqual(self.fight[34], 8)
            self.assertEqual(self.fight[172:183], ore + (1, start, end))
            self.assertEqual(self.fight[183:], (0,) * 8)
            self.assertEqual(self.fight[32], 1)

    def test_collector_orders_are_private_and_durable(self):
        key = os.urandom(16)
        with self.connect(key) as peer, self.connect() as observer:
            # Fill Cinderite, queue both kinds and run an advanced Limespar robot.
            orders = [(253, 13, 1, 0, 14750), (256, 1, 2, 0, 9750),
                      (256, 1, 2, 1, 9750), (258, 2, 3, 8, 9750), (258, 1, 3, 0, 4750)]
            for i, (action, amount, order, result, balance) in enumerate(orders, 1):
                peer.sendall(self.command(peer, VERSION, i, 0, 0, 0, 0, 0, 0, 0, 0,
                                          action=action, request=i, transaction=order, batches=amount))
                for _ in range(5):
                    self.read(peer)
                self.assertEqual((self.fight[17], self.fight[34]), (balance, result))
            stored = self.collectors
            self.assertEqual(stored[0][:2], (1, 1))
            self.assertEqual(stored[0][14:], (12, 0))
            self.assertTrue(all(0 < t <= self.fight[67] for t in stored[0][2:14]))
            self.assertEqual(stored[1], (0,) * 16)
            self.assertEqual(stored[2][14:], (1, 1))
            observer.sendall(self.command(observer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
            _, ships = self.read(observer)
            self.assertEqual(len(ships), 2)
            self.assertEqual(self.collectors, [(0,) * 16] * 3)
            peer.shutdown(socket.SHUT_WR)
            while peer.recv(4096):
                pass
        with self.connect(key) as peer:
            peer.sendall(self.command(peer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0,
                                      action=258, request=1, transaction=3))
            self.read(peer)
            self.assertEqual(self.collectors, stored)
            self.assertEqual((self.fight[17], self.fight[32], self.fight[34]), (4750, 3, 1))

    def test_cargo_rejections_leave_hold_and_foundry_untouched(self):
        with self.connect() as peer:
            for i, (action, index, amount, result) in enumerate([
                (259, 0, 0xffffffff, 56), (260, 7, 1, 56), (261, 7, 1, 57),
                (261, 6, 1, 58), (261, 3, 10000, 3),
                (262, 3, 1, 56), (263, 4, 1, 59), (264, 3, 1, 59), (265, 7, 1, 59),
                (269, 4, 10000, 3),
            ], 1):
                order = [0] * 8
                order[index] = amount
                peer.sendall(self.command(peer, VERSION, i, 0, 0, 0, 0, 0, 0, 0, 0,
                                          action=action, request=i, transaction=1, manifest=order))
                for _ in range(5):
                    self.read(peer)
                self.assertEqual((self.fight[17], self.fight[32], self.fight[34]), (18000, 0, result))
                self.assertEqual(self.fight[183:], (0,) * 8)
                # Production may settle on a UTC minute during this test.
                if i > 1 and self.fight[67] // 60 == minute:
                    self.assertEqual(self.fight[68:76], stock)
                minute, stock = self.fight[67] // 60, self.fight[68:76]

    @unittest.skipUnless(os.getenv("DORBIT_TEST_LONG") == "1", "Wait for a one-minute ore shipment")
    def test_refine_delivery_and_retry_after_reconnect(self):
        key = os.urandom(16)
        ore = (20, 10, 0, 0, 0, 0, 0, 0)
        alloy = (0, 0, 0, 1, 0, 0, 0, 0)
        with self.connect(key) as peer:
            peer.sendall(self.command(peer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0,
                                      action=250, request=1, transaction=1, manifest=ore))
            self.read(peer)
            self.assertEqual(self.fight[172:180], ore)
            self.assertEqual(self.fight[182] - self.fight[181], 60)
            peer.shutdown(socket.SHUT_WR)
            while peer.recv(4096):
                pass
        time.sleep(61)
        for expected in (0, 1):
            with self.connect(key) as peer:
                peer.sendall(self.command(peer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0,
                                          action=261, request=1, transaction=2, manifest=alloy))
                self.read(peer)
                self.assertEqual((self.fight[17], self.fight[32], self.fight[34]), (18000, 2, expected))
                self.assertEqual(self.fight[172:183], (0,) * 11)
                self.assertEqual(self.fight[183:], alloy)
                peer.shutdown(socket.SHUT_WR)
                while peer.recv(4096):
                    pass

    def test_foundry_transactions_survive_reconnect(self):
        key = os.urandom(16)
        with self.connect(key) as peer:
            # First build Basic II, replay it, then disable Solar.
            for i, action, order, result in [(1, 22, 1, 0), (2, 22, 1, 1), (3, 83, 2, 0)]:
                peer.sendall(self.command(peer, VERSION, i, 0, 0, 0, 0, 0, 0, 0, 0,
                                          action=action, request=i, transaction=order))
                for _ in range(5):
                    self.read(peer)
                self.assertEqual((self.fight[17], self.fight[32], self.fight[34]), (17500, order, result))
                self.assertGreater(self.fight[76], self.fight[67])
            finish = self.fight[76]
            peer.shutdown(socket.SHUT_WR)
            while peer.recv(4096):
                pass
        with self.connect(key) as peer:
            peer.sendall(self.command(peer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
            self.read(peer)
            self.assertEqual((self.fight[17], self.fight[76], self.fight[100], self.fight[113]),
                             (17500, finish, 1, 0))

    def test_research_rejections_do_not_spend_points_or_stock(self):
        with self.connect() as peer:
            for i, action, result in [(1, 94, 35), (2, 95, 33), (3, 105, 37)]:
                peer.sendall(self.command(peer, VERSION, i, 0, 0, 0, 0, 0, 0, 0, 0,
                                          action=action, request=i, transaction=1))
                for _ in range(5):
                    self.read(peer)
                self.assertEqual((self.fight[17], self.fight[32], self.fight[34]), (18000, 0, result))
                self.assertEqual(self.fight[125:137], (0,) * 12)
                self.assertEqual(self.fight[41], 0)

    def test_mender_and_storage_survive_reconnect(self):
        key = os.urandom(16)
        with self.connect(key) as peer:
            for i, action, revision, result in [(1, 106, 1, 0), (2, 109, 2, 0), (3, 106, 1, 1)]:
                peer.sendall(self.command(peer, VERSION, i, 0, 0, 0, 0, 0, 0, 0, 0,
                                          action=action, request=i, transaction=revision))
                for _ in range(5):
                    self.read(peer)
                self.assertEqual((self.fight[17], self.fight[34]), (8000, result))
            peer.shutdown(socket.SHUT_WR)
            while peer.recv(4096):
                pass
        with self.connect(key) as peer:
            peer.sendall(self.command(peer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
            self.read(peer)
            self.assertEqual(self.fight[137:144], (1, 0, 0, 1, 0, 1, 0))
            peer.sendall(self.command(peer, VERSION, 2, 0, 0, 0, 0, 0, 0, 0, 0,
                                      action=112, request=1, transaction=3))
            for _ in range(5):
                self.read(peer)
            self.assertEqual(self.fight[137:144], (1, 0, 0, 0, 0, 1, 0))
            self.assertEqual((self.fight[17], self.fight[32]), (8000, 3))

    def test_generator_changes_speed_and_shield_after_reconnect(self):
        key = os.urandom(16)
        with self.connect(key) as peer:
            # Vector I in slot three and Ward I in slot four.
            for i, action in enumerate((123, 165, 116, 172), 1):
                peer.sendall(self.command(peer, VERSION, i, 0, 0, 0, 0, 0, 0, 0, 0,
                                          action=action, request=i, transaction=i))
                for _ in range(5):
                    pilot, ships = self.read(peer)
                self.assertEqual((self.fight[32], self.fight[34]), (i, 0))
                self.assertEqual(ships[pilot][19], 4100 if i == 1 else 4300)
            self.assertTrue(1000 < self.fight[11] < 2000)
            self.assertEqual(self.fight[158:164], (0, 13, 7, 0, 14, 14))
            peer.shutdown(socket.SHUT_WR)
            while peer.recv(4096):
                pass
        with self.connect(key) as peer:
            for i in range(1, 38):
                peer.sendall(self.command(peer, VERSION, i, 1, 0, 0, 0, 0, 0, 0, 0))
                pilot, ships = self.read(peer)
            self.assertEqual((self.fight[11], self.fight[17], self.fight[32]), (2000, 8000, 4))
            self.assertEqual(ships[pilot][5], 4300)

    @unittest.skipUnless(os.getenv("DORBIT_TEST_LONG") == "1", "Extended radiation flight")
    def test_repair_after_radiation(self):
        # The vertical route from the launch pad is clear all the way to
        # the 4 km boundary. Fly back inside and let combat lock expire.
        with self.connect() as peer:
            seq = 0

            def tick(up=0, cruise=0, action=0, order=0, fire=0):
                nonlocal seq
                seq += 1
                peer.sendall(self.command(peer, VERSION, seq, 0, 0, up, 0, 0, 0, cruise, 0,
                                          fire=fire, action=action, transaction=order, request=seq if action else 0))
                for _ in range(5 if action else 1):
                    pilot, ships = self.read(peer)
                return ships[pilot]

            tick(action=106, order=1)
            tick(action=109, order=2)
            self.assertEqual(self.fight[140], 1)
            for _ in range(400):
                tick(1, 1)
                if self.fight[35]:
                    break
            self.assertGreater(self.fight[35], 0)
            tick(-1, action=7, order=3)
            self.assertEqual(self.fight[34], 44)  # CombatLock
            for _ in range(320):
                ship = tick(-1)
                if not self.fight[35] and not ship[16]:
                    break
            self.assertLess(ship[2], 400000)
            self.assertEqual(ship[16], 0)
            before = self.fight[12]
            tick(-1, action=7, order=3)
            self.assertEqual((self.fight[34], self.fight[143]), (41, 1))
            self.assertGreater(self.fight[12], before)
            tick(-1, action=7, order=3)
            self.assertEqual((self.fight[34], self.fight[143]), (42, 0))
            tick(-1, action=7, order=3)
            self.assertEqual(self.fight[143], 1)
            for _ in range(5):
                tick(fire=1)
            self.assertEqual((self.fight[143], self.fight[17], self.fight[32]), (0, 8000, 2))

    def test_laser_slots_survive_reconnect(self):
        key = os.urandom(16)
        with self.connect(key) as peer:
            # Remove the starter, fit it in slot four, then fit another in slot two.
            for i, action, order in [(1, 245, 1), (2, 240, 2), (3, 220, 3), (4, 230, 4), (5, 245, 1)]:
                peer.sendall(self.command(peer, VERSION, i, 0, 0, 0, 0, 0, 0, 0, 0,
                                          action=action, request=i, transaction=order))
                for _ in range(5):
                    self.read(peer)
                self.assertEqual(self.fight[34], 1 if i == 5 else 0)
                if i == 1:
                    self.assertEqual((self.fight[29], self.fight[30]), (0, 1))
            peer.shutdown(socket.SHUT_WR)
            while peer.recv(4096):
                pass
        with self.connect(key) as peer:
            peer.sendall(self.command(peer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
            self.read(peer)
            self.assertEqual((self.fight[17], self.fight[29], self.fight[30], self.fight[32]), (8000, 2, 0, 4))
            self.assertEqual(self.fight[168:172], (0, 1, 0, 1))

    def test_disconnect_after_purchase_and_persistent_fit(self):
        key = os.urandom(16)
        with self.connect(key) as peer:
            peer.sendall(self.command(peer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0, action=5, request=1))
            pilot, ships = self.read(peer)
            self.assertEqual(ships[pilot][18], 1)
            for _ in range(4):
                self.read(peer)
            peer.sendall(self.command(peer, VERSION, 2, 0, 0, 0, 0, 0, 0, 0, 0,
                                      action=2, request=2, transaction=1, life=1))
            # Discard the reply. A close before the tick may cancel the operation.
            peer.shutdown(socket.SHUT_WR)
            while peer.recv(4096):
                pass
        with self.connect(key) as peer:
            for i, action, transaction in ((1, 2, 1), (2, 2, 1), (3, 3, 2)):
                peer.sendall(self.command(peer, VERSION, i, 0, 0, 0, 0, 0, 0, 0, 0, action=action,
                                          request=i, transaction=transaction))
                for _ in range(5):
                    self.read(peer)
                self.assertEqual(self.fight[17], 8000)
                self.assertEqual(self.fight[32], transaction)
            self.assertEqual(self.fight[29], 2)
            peer.shutdown(socket.SHUT_WR)
            while peer.recv(4096):
                pass
        with self.connect(key) as peer:
            peer.sendall(self.command(peer, VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0))
            self.read(peer)
            self.assertEqual((self.fight[17], self.fight[29], self.fight[32]), (8000, 2, 2))
