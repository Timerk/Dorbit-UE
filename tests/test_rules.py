"""Run the portable game-rule suites on Linux with no engine installation."""
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import unittest


@unittest.skipUnless(sys.platform == "linux", "Native Linux C++17 rule tests")
class GameRulesTest(unittest.TestCase):
    def run_rules(self, name, snapshots=False):
        source = Path(__file__).resolve().with_name(name + ".cpp")
        with tempfile.TemporaryDirectory() as work:
            exe = Path(work) / name
            subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-O2",
                            "-fno-exceptions", "-fno-rtti", source, "-o", exe],
                           cwd=work, check=True, timeout=90)
            args = [exe]
            if name in ("flight_autopilot", "map_one_contacts", "patrol_homes", "campaign_play", "campaign_journey", "campaign_cockpit",
                        "roll_call", "expedition", "story_intercepts", "station_assault", "gate_crew"):
                args.append(source.parents[1] / "Unreal/Server/map1.colliders")
            if snapshots:
                packets = Path(work) / "snapshots.bin"
                args.append(packets)
            subprocess.run(args, cwd=work, check=True, timeout=120 if name in ("campaign_journey", "campaign_cockpit", "gate_crew") else 30)
            if snapshots:
                return packets.read_bytes()

    def test_combat_signals(self):
        from Unreal import flight_wire as wire

        data = self.run_rules("combat_signals", snapshots=True)
        self.assertEqual(len(data), wire.SNAPSHOT_SIZE)
        sender, reader = socket.socketpair()
        with sender, reader:
            reader.settimeout(2)
            sender.sendall(data)
            _, active = wire.snapshot(reader, signals=True)[-1]
        self.assertEqual(active[1][1][0][4], 0)
        self.assertEqual(active[2][1][0][4], 3)
        self.assertEqual(active[2][1][2][4:7], (4, 5, 31))

    def test_campaign_cockpit(self):
        self.run_rules("campaign_cockpit")

    def test_station_comparison(self):
        self.run_rules("station_comparison")

    def test_service_controls(self):
        self.run_rules("service_controls")

    def test_instrument_rules(self):
        self.run_rules("instrument_rules")

    def test_drive_visuals(self):
        self.run_rules("drive_visuals")

    def test_sector_inspection(self):
        self.run_rules("sector_inspection")

    def test_first_flight(self):
        self.run_rules("first_flight")

    def test_offline_wingman(self):
        self.run_rules("offline_wingman")

    def test_gate_crew(self):
        from Unreal import flight_wire as wire

        data = self.run_rules("gate_crew", snapshots=True)
        self.assertEqual(len(data), 69 * wire.SNAPSHOT_SIZE)
        sender, reader = socket.socketpair()
        with sender, reader:
            reader.settimeout(2)

            def read(pilot, sector):
                nonlocal data
                sender.sendall(data[:wire.SNAPSHOT_SIZE])
                data = data[wire.SNAPSHOT_SIZE:]
                owner, _, ships, view, contacts, _, _, _, _, gate, *_, drops = wire.snapshot(reader, drops=True)
                self.assertEqual(owner, pilot)
                self.assertEqual(list(ships), [1] if sector in (1, 2, 3) else [1, 2])
                self.assertTrue(all(ship[20] == sector for ship in ships.values()))
                return view, contacts, gate, drops

            # Patrol map, assembly cost, operation RP, victory RP, Pulse IV and two-pilot wave sizes.
            for patrol, cost, bonus, points, ammo, waves in (
                    (1, 20, 2, 6, 15000, (4, 7, 7, 10, 11, 11, 10)),
                    (2, 24, 3, 10, 25000, (6, 9, 7, 12, 4, 13, 13, 10)),
                    (3, 28, 4, 15, 40000, (7, 12, 8, 15, 4, 15, 16, 17, 13))):
                arena = patrol + 3
                index = patrol - 1
                slot = slice(3 * index, 3 * index + 3)
                _, _, signal, drops = read(1, patrol)
                self.assertEqual(signal[slot], (0, 1, 0))
                self.assertTrue(any(mask & (1 << index) for mask in drops[:-1]))
                _, _, stock, _ = read(1, patrol)
                parts, state, progress = stock[slot]
                self.assertEqual((state, progress), (2, 0))
                self.assertGreaterEqual(parts, cost)
                _, _, portal, _ = read(1, 0)
                self.assertEqual(portal[slot], (parts - cost, 0, 0))
                self.assertEqual(portal[9:], (arena, 1, 1, 0, 0, 720, 3, 0, 0))
                for wave, count in enumerate(waves, 1):
                    for pilot in (1, 2):
                        _, contacts, gate, _ = read(pilot, arena)
                        self.assertEqual(gate[9:], (arena, 2, 1, 2, wave, 0, 3, 1, 0))
                        self.assertEqual(sum(not unit[11] for unit in contacts), count)

                awards = {}
                for pilot in (1, 2):
                    view, contacts, gate, _ = read(pilot, arena)
                    self.assertEqual(gate[9:17], (arena, 4, 1, 2, len(waves), 5400, 3, 1))
                    self.assertTrue(all(unit[11] for unit in contacts))
                    self.assertEqual((view[41], view[44]), (points + (bonus if pilot == 1 else 0), ammo))
                    awards[pilot] = view[17], view[41:45], gate[:9]
                for pilot in (1, 2):
                    view, _, gate, _ = read(pilot, 0)
                    self.assertEqual(gate[9:], (0,) * 9)
                    self.assertEqual((view[17], view[41:45], gate[:9]), awards[pilot])

    def test_galaxy_gates(self):
        self.run_rules("galaxy_gates")
        from Unreal import flight_wire as wire

        data = self.run_rules("gate_play", snapshots=True)
        self.assertEqual(len(data), 6 * wire.SNAPSHOT_SIZE)
        sender, reader = socket.socketpair()
        with sender, reader:
            reader.settimeout(2)
            for arena, size, boss, wave in ((4, 13, 14, 7), (5, 16, 17, 8), (6, 20, 20, 9)):
                for pilot in (3, 4):
                    sender.sendall(data[:wire.SNAPSHOT_SIZE])
                    data = data[wire.SNAPSHOT_SIZE:]
                    owner, _, ships, _, contacts, _, _, story, jobs, gate, hunts, trade, field, assault = wire.snapshot(reader)
                    self.assertEqual(assault, (0,) * 18)
                    self.assertEqual((owner, list(ships)), (pilot, [pilot]))
                    self.assertEqual(ships[pilot][20], arena if pilot == 3 else 0)
                    self.assertEqual(jobs[0], pilot - 2)
                    self.assertEqual(gate[:9], (0, pilot - 3) + (0,) * 7)
                    self.assertEqual(gate[9:], (arena, 2, 3, 1, wave, 0, 3, 1, 0))
                    self.assertEqual((hunts, trade), ({}, (0,) * 48))
                    self.assertEqual(field[:2], (1 << (16 + pilot - 3),) * 2)
                    self.assertEqual(story[-1], 0)  # No campaign warning from an arena wave.
                    self.assertEqual(field[2:12], (0,) * 10)
                    self.assertEqual(field[12], 0)  # Private memory mask precedes the eight shared stages.
                    self.assertEqual(field[13:], (0,) * 8 + (-1, 0, 0))
                    self.assertEqual(len(contacts), size if pilot == 3 else 7)
                    if pilot == 3:
                        self.assertEqual(contacts[-1][8:10], (size, boss))
                        self.assertEqual(contacts[-1][11], 0)
                    else:
                        self.assertEqual([unit[8:10] for unit in contacts[5:]], [(6, 1), (7, 0)])
                        self.assertTrue(all(unit[11] == 1 for unit in contacts[5:]))

    def test_sector_geometry(self):
        self.run_rules("sector_geometry")

    def test_sector_routes(self):
        self.run_rules("sector_routes")

    def test_patrol_homes(self):
        from Unreal import flight_wire as wire

        data = self.run_rules("patrol_homes", snapshots=True)
        self.assertEqual(len(data), 2 * wire.SNAPSHOT_SIZE)
        sender, reader = socket.socketpair()
        with sender, reader:
            reader.settimeout(2)
            sender.sendall(data[:wire.SNAPSHOT_SIZE])
            guard = wire.snapshot(reader)[4][0]
            self.assertEqual((guard[7], guard[10:15], guard[17], guard[37]), (999, (2, 0, 0, 0, 0), 0, 1))
            sender.sendall(data[wire.SNAPSHOT_SIZE:])
            fan = wire.snapshot(reader)[4][3]
            self.assertEqual((fan[8:10], fan[17], fan[37]), ((4, 8), 31, 0))
            self.assertTrue(all(any(fan[i:i + 3]) for i in range(18, 33, 3)))

    def test_sector_enemies(self):
        self.run_rules("sector_enemies")

    def test_campaign(self):
        self.run_rules("campaign")
        self.run_rules("campaign_play")
        self.run_rules("campaign_journey")

    def test_station_assault(self):
        from Unreal import flight_wire as wire

        data = self.run_rules("station_assault", snapshots=True)
        self.assertEqual(len(data), wire.SNAPSHOT_SIZE)
        sender, reader = socket.socketpair()
        with sender, reader:
            reader.settimeout(2)
            sender.sendall(data)
            owner, _, ships, view, contacts, *_, assault, grades, utilities = wire.snapshot(
                reader, engineering=True, utilities=True)
        self.assertEqual((ships[owner][19], view[11], view[21]), (4108, 1012, 9998))
        self.assertEqual((grades[30], grades[45], grades[46]), (12, 3, 1))
        self.assertEqual((utilities[:4], utilities[8:12]), ((1, 0, 1, 0), (5, 0, 4, 2)))
        self.assertEqual((len(contacts), assault[:3], assault[6]), (19, (2, 1, 1), 3))
        self.assertAlmostEqual(sum(contacts[7][6:8]), 1500 - 65 * 1.012 * 2.6, places=3)

    def test_story_intercepts(self):
        self.run_rules("story_intercepts")

    def test_hunt_board(self):
        self.run_rules("hunt_board")

    def test_roll_call(self):
        self.run_rules("roll_call")

    def test_expedition(self):
        self.run_rules("expedition")

    def test_autopilot(self):
        self.run_rules("flight_autopilot")

    def test_flight_network(self):
        self.run_rules("flight_network")

    def test_flight_timing(self):
        self.run_rules("flight_timing")

    def test_equipment_orders(self):
        self.run_rules("equipment_orders")

    def test_lasers(self):
        self.run_rules("laser_bay")

    def test_generators(self):
        self.run_rules("generators")

    def test_utilities(self):
        self.run_rules("utilities")

    def test_mender(self):
        self.run_rules("repair_kit")

    def test_research(self):
        self.run_rules("research_rules")

    def test_engineering(self):
        self.run_rules("engineering")

    def test_shipyard(self):
        self.run_rules("shipyard")

    def test_shipyard_services(self):
        self.run_rules("shipyard_services")

    def test_shipments(self):
        self.run_rules("shipments")

    def test_resource_boosts(self):
        self.run_rules("resource_boosts")

    def test_ship_refining(self):
        self.run_rules("ship_refining")

    def test_foundry(self):
        self.run_rules("foundry_rules")

    def test_foundry_forecast(self):
        self.run_rules("foundry_forecast")

    def test_rockets(self):
        self.run_rules("rocket_weapons")

    def test_contacts(self):
        self.run_rules("map_one_contacts")

    def test_sentinel(self):
        self.run_rules("sentinel_rules")

    def test_station(self):
        self.run_rules("station_rules")

    def test_account(self):
        self.run_rules("pilot_account")

    def test_gate_rewards(self):
        self.run_rules("gate_rewards")

    def test_player_trading(self):
        self.run_rules("player_trading")
