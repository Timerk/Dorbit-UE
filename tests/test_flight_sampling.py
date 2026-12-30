"""Exercise the private pair launcher and traffic without a game or server."""
from pathlib import Path
import struct
import tempfile
import time
import unittest
from unittest.mock import MagicMock, patch

from Unreal import flight_wire as wire, trial


def packet(owner, ack, x, hull=3000, count=10):
    data = bytearray(wire.SNAPSHOT_SIZE)
    wire.HEADER.pack_into(data, 0, wire.VERSION, owner, ack)
    for i in range(count):
        struct.pack_into("<If", data, wire.HEADER.size + i * wire.SHIP.size, i + 1, x)
    struct.pack_into("<f", data, wire.VIEW_OFFSET + 10 * 4, hull)
    return data


def peer_with(*packets):
    peer = MagicMock()
    peer.__enter__.return_value = peer
    # Split each snapshot inside the header.
    peer.recv.side_effect = [part for data in packets for part in (data[:5], data[5:])]
    return peer


class TrafficTest(unittest.TestCase):
    def test_controller_inventory(self):
        with patch.multiple(wire, VERSION=0x20425244, SNAPSHOT_SIZE=12588):
            data = packet(1, 0, 0)
            self.assertEqual(wire.snapshot(peer_with(data), signals=True)[-1][1], {})
            with self.assertRaisesRegex(ValueError, "No stored controller"):
                wire.snapshot(peer_with(data), controllers=True)
        data = packet(1, 0, 0)
        counts = (1, 1, 0, 2, 0, 1, 1)
        struct.pack_into("<3I", data, wire.VIEW_OFFSET + 628, 3, 0, 1)
        struct.pack_into("<I", data, wire.YARD_OFFSET + 64 * 4, 1)
        struct.pack_into("<4I", data, wire.UTILITIES_OFFSET, 0, 0, 4, 1)
        struct.pack_into("<7I", data, 12588, *counts)
        self.assertEqual(wire.snapshot(peer_with(data), controllers=True)[-1], counts)
        for i in range(7):
            bad = bytearray(data)
            struct.pack_into("<I", bad, 12588 + 4*i, counts[i] + 1)
            with self.assertRaisesRegex(ValueError, "controller counts"):
                wire.snapshot(peer_with(bad))

    def test_release_snapshot_boundaries(self):
        for version, size in ((0x1E425244, 10404), (0x1F425244, 10428)):
            with self.subTest(version=version), patch.multiple(wire, VERSION=version, SNAPSHOT_SIZE=size):
                data = packet(1, 0, 0)
                view = wire.snapshot(peer_with(data), drops=size == 10428)
                self.assertEqual(len(view), 15 if size == 10428 else 14)
                with self.assertRaises(ValueError):
                    wire.snapshot(peer_with(data), signals=True)

    def test_authority_weapon_events(self):
        data = packet(1, 0, 0)
        struct.pack_into("<3I", data, wire.CONTACT_OFFSET + 32, 1, 0, 4)
        struct.pack_into("<I", data, 10428, 17)
        struct.pack_into("<2I", data, 10788, 2, 0)
        struct.pack_into("<3I4B", data, 10796, 7, 14, 4, 1, 3, 1, 0)
        _, active = wire.snapshot(peer_with(data), signals=True)[-1]
        self.assertEqual(active[2][1][0][:7], (7, 14, 4, 1, 3, 1, 0))
        for pos, fmt, value in ((10512, "I", 9), (10516, "f", float("inf")), (10788, "I", 1),
                                (10792, "I", 1), (10800, "I", 6), (10804, "I", 3), (10809, "B", 4),
                                (10812, "f", float("nan")), (10916, "f", float("inf"))):
            bad = bytearray(data)
            struct.pack_into("<" + fmt, bad, pos, value)
            with self.subTest(offset=pos), self.assertRaises(ValueError):
                wire.snapshot(peer_with(bad))

    def test_owner_pulse_survives_a_snapshot_gap(self):
        data = packet(1, 0, 0)
        struct.pack_into("<3I", data, wire.CONTACT_OFFSET + 32, 1, 0, 4)
        struct.pack_into("<I", data, wire.SIGNAL_OFFSET, 200)
        source = wire.SIGNAL_OFFSET + wire.SIGNALS.size
        struct.pack_into("<2I", data, source, 1, 0)
        struct.pack_into("<3I4B", data, source + wire.SOURCE.size, 7, 80, 4, 1, 2, 1, 0)
        _, active = wire.snapshot(peer_with(data), signals=True)[-1]
        self.assertEqual(active[1][1][0][4], 2)
        struct.pack_into("<I", data, wire.SIGNAL_OFFSET, 201)
        with self.assertRaisesRegex(ValueError, "weapon event"):
            wire.snapshot(peer_with(data))

    def test_owner_only_lane_and_concurrent_burst(self):
        data = packet(2, 0, 0)
        first = wire.CONTACT_OFFSET + 32
        second = first + wire.CONTACT.size
        struct.pack_into("<7I", data, first, 1, 2, 1, 0, 2, 2, 24)  # Heavy committed its fan.
        struct.pack_into("<7I", data, second, 2, 11, 1, 0, 2, 2, 12)  # Custodian tracking burst.
        lane = wire.SIGNAL_OFFSET + 21 * 4
        struct.pack_into("<I", data, lane, 1)
        self.assertEqual(wire.snapshot(peer_with(data), signals=True)[-1][0][21], 1)
        for offset, value in ((lane, 0), (lane, 2), (first + 16, 1), (first + 24, 25),
                              (first + 12, 1), (first + 4, 9), (second + 4, 0)):
            bad = bytearray(data)
            struct.pack_into("<I", bad, offset, value)
            with self.subTest(offset=offset, value=value), self.assertRaises(ValueError):
                wire.snapshot(peer_with(bad))

    def test_docking_and_same_tick_weapon_events(self):
        data = packet(1, 0, 0)
        struct.pack_into("<3I", data, wire.CONTACT_OFFSET + 32, 1, 0, 4)
        struct.pack_into("<I", data, wire.SIGNAL_OFFSET, 20)
        source = wire.SIGNAL_OFFSET + wire.SIGNALS.size
        for index in range(2):
            slot = source + index * wire.SOURCE_SIZE
            struct.pack_into("<2I", data, slot, index + 1, 0)
            struct.pack_into("<3I4B", data, slot + wire.SOURCE.size, 1, 20, 4, 1, 0, 1, 0)
        self.assertEqual(set(wire.snapshot(peer_with(data), signals=True)[-1][1]), {1, 2})
        # A docked observer can still receive another pilot's launch.
        struct.pack_into("<I", data, wire.HEADER.size + 19 * 4, 1)
        with self.assertRaisesRegex(ValueError, "weapon source"):
            wire.snapshot(peer_with(data))
        data[source:source + wire.SOURCE_SIZE] = bytes(wire.SOURCE_SIZE)
        rocket = source + wire.SOURCE_SIZE + wire.SOURCE.size + wire.EVENT.size
        struct.pack_into("<3I4B", data, rocket, 2, 20, 4, 1, 0, 1, 1)
        self.assertEqual(set(wire.snapshot(peer_with(data), signals=True)[-1][1]), {2})
        # A same-tick kill leaves the launch flash but no active tip.
        struct.pack_into("<I", data, wire.CONTACT_OFFSET + 44, 1)
        with self.assertRaisesRegex(ValueError, "weapon event"):
            wire.snapshot(peer_with(data))
        data[rocket + 15] = 0
        self.assertEqual(wire.snapshot(peer_with(data), signals=True)[-1][1][2][1][1][6], 0)

    def run_traffic(self, peers, deadline=None):
        player = MagicMock(returncode=0)
        player.poll.side_effect = [None, None, 0]
        with patch.object(wire.socket, "create_connection", side_effect=peers):
            return wire.fly_traffic("127.0.0.1:7777", player, deadline or time.monotonic() + 10)

    def test_drop_masks_and_closed_gate(self):
        data = packet(1, 1, 0)
        location = wire.HEADER.size + 21 * 4
        struct.pack_into("<I", data, location, 2)
        struct.pack_into("<I", data, wire.CONTACT_OFFSET + 36 * 4, 1)
        data[10404] = 5
        data[10424] = 2
        self.assertEqual(wire.snapshot(peer_with(data), drops=True)[-1], (5,) + (0,) * 19 + (2,))
        for offset, value in ((10404, 8), (10405, 2), (10423, 1), (location, 7),
                              (10424, 3), (wire.GATE_OFFSET + 9 * 4, 4)):
            invalid = bytearray(data)
            invalid[offset] = value
            with self.assertRaisesRegex(ValueError, "Invalid gate"):
                wire.snapshot(peer_with(invalid))

    def test_owner_trajectories_and_transport_flag(self):
        data = packet(1, 1, 0)
        struct.pack_into("<I", data, wire.VIEW_OFFSET + 62 * 4, 2)
        shots = [(120., 54., -11., 2, 8, 320, 0, 1), (80., 5., 30., 3, 5, 7, 2, 5)]
        for i, shot in enumerate(shots):
            struct.pack_into("<3fIIHBB", data, 9920 + i * 24, *shot)
        struct.pack_into("<I", data, 10400, 1)
        self.assertEqual(wire.snapshot(peer_with(data), projectiles=True, premium=True)[-2:], (shots, 1))
        for pos, fmt, value in ((10400, "I", 2), (9920, "f", float("inf")), (9932, "I", 8),
                                (9940, "H", 481), (9942, "B", 1), (wire.VIEW_OFFSET + 248, "I", 21)):
            bad = bytearray(data)
            struct.pack_into("<" + fmt, bad, pos, value)
            with self.subTest(offset=pos), self.assertRaises(ValueError):
                wire.snapshot(peer_with(bad))

    def test_v33_record_boundaries_and_separate_locks(self):
        command = wire.command(bytes(16), wire.VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0,
                               encounter=7, target=2, rocket_target=3, rocket_life=9)
        self.assertEqual((wire.VERSION, len(command)), (0x21425244, 128))
        self.assertEqual(struct.unpack_from("<3I", command, 116), (2, 3, 9))
        data = packet(1, 1, 0)
        self.assertEqual(len(data), 12616)
        struct.pack_into("<3I", data, 1844, 4, 599, 59)  # Final engine reserve.
        struct.pack_into("<I", data, 1856 + 4 * 152 + 32, 5)
        struct.pack_into("<3I", data, 1856 + 6 * 152 + 32, 7, 10, 3)
        struct.pack_into("<4I", data, 4896, 2, 3, 3, 9)
        struct.pack_into("<3I", data, 96, 7, 42, 8)  # Sector, gate cooldown and model.
        struct.pack_into("<4I", data, 4912, 15, 8, 258, 1)
        struct.pack_into("<I", data, 7596, 59)
        struct.pack_into("<4BIHBB", data, 7600, 63, 0, 0, 0, 910, 220, 2, 62)
        struct.pack_into("<b7Bb3B", data, 7612, 2, 2, 5, 1, 2, 1, 0, 0, 0, 27, 0, 0)
        struct.pack_into("<18I", data, 7624, *range(18))
        struct.pack_into("<5I", data, 1116, 3, 1, 2, 4500, 2)
        struct.pack_into("<13I", data, 7696, 0, 1, 11, 5, 2, 3, 900, 1, 9, 0, 1, 100000, 6)
        struct.pack_into("<12II12HI12H10I", data, 7748, *range(48))
        struct.pack_into("<13I8BbBH", data, 7892, 15, 15, 6, *([0] * 9), 17, 3, 2, 2, 2, 0, 0, 0, 2, 5, 179, 0)
        _, _, ships, view, contacts, targets, yard, campaign, jobs, gate, hunts, trade, field, assault = wire.snapshot(peer_with(data))
        self.assertEqual(assault, (0,) * 18)
        self.assertEqual(trade, tuple(range(48)))
        self.assertEqual(gate, tuple(range(18)))
        self.assertEqual(hunts, {0: (3, 1, 2, 4500, 2), 1: (5, 2, 3, 900, 1), 11: (9, 0, 1, 100000, 6)})
        self.assertEqual(field[:3], (15, 15, 6))
        self.assertEqual(field[12:], (17, 3, 2, 2, 2, 0, 0, 0, 2, 5, 179, 0))
        self.assertEqual(jobs, (2, 2, 5, 1, 2, 1, 0, 0, 0, 27, 0, 0))
        self.assertEqual(ships[1][20:], (7, 42, 8))
        self.assertEqual(yard[:4], (15, 8, 258, 1))
        self.assertEqual(yard[-1], 59)
        self.assertEqual(campaign, (63, 0, 0, 0, 910, 220, 2, 62))
        self.assertEqual(view[-3:], (4, 599, 59))
        self.assertEqual(contacts[4][8], 5)
        self.assertEqual(contacts[6][8:11], (7, 10, 3))
        data[7611] = 65
        with self.assertRaises(ValueError):
            wire.snapshot(peer_with(data))
        data[7611] = 0
        struct.pack_into("<I", data, 7940, 32)
        with self.assertRaises(ValueError):
            wire.snapshot(peer_with(data))
        self.assertEqual(targets, (2, 3, 3, 9))

    def test_engineering_suffix_and_ninth_trade_bit(self):
        data = packet(1, 1, 0)
        struct.pack_into("<H", data, 7748 + 52, 411)
        data[7956 + 30] = 11
        struct.pack_into("<I", data, 9832, 2)
        decoded = wire.snapshot(peer_with(data), engineering=True)
        self.assertEqual((decoded[11][13], decoded[-1][30], decoded[-1][-1]), (411, 11, 2))
        self.assertEqual(len(wire.snapshot(peer_with(data))), 14)
        struct.pack_into("<4I", data, 9856, 1, 0, 1, 0)
        data[9916:9920] = bytes((5, 0, 4, 2))
        grades, utilities = wire.snapshot(peer_with(data), engineering=True, utilities=True)[-2:]
        self.assertEqual((grades[-1], utilities[:4], utilities[-4:]), (2, (1, 0, 1, 0), (5, 0, 4, 2)))
        self.assertEqual(wire.snapshot(peer_with(data), utilities=True)[-1], utilities)
        data[7956 + 30] = 21
        with self.assertRaises(ValueError):
            wire.snapshot(peer_with(data))
        command = wire.command(bytes(16), wire.VERSION, 1, 0, 0, 0, 0, 0, 0, 0, 0, action=570,
                               request=3, transaction=4, manifest=(1, 1, 0, 11, 1, 12, 0, 0))
        self.assertEqual(struct.unpack_from("<8I", command, 84), (1, 1, 0, 11, 1, 12, 0, 0))

    def test_m1_assault_summary_and_last_fleet_slot(self):
        data = packet(1, 1, 0)
        for index in range(7, 19):
            struct.pack_into("<3I", data, 1856 + index * 152 + 32, index + 1, 0 if index < 13 else 1, 7)
        state = (2, 2, 5, 5, 0, 0, 12, 1, 0, 0, 80, 90, 100, 0, 0, 0, 0, 0)
        struct.pack_into("<8B2H8B", data, 9836, *state)
        struct.pack_into("<I", data, 9832, 2)  # Final stored grade immediately before the assault.
        *result, grades = wire.snapshot(peer_with(data), engineering=True)
        self.assertEqual((grades[-1], result[-1]), (2, state))
        self.assertEqual((len(result[4]), result[4][-1][8:11]), (19, (19, 1, 7)))
        data[9836 + 5] = 7
        with self.assertRaises(ValueError):
            wire.snapshot(peer_with(data))

    def test_gate_rosters_keep_the_same_private_offsets(self):
        for sector, count in ((4, 13), (5, 16), (6, 20)):
            data = packet(1, 1, 0)
            struct.pack_into("<I", data, 96, sector)
            struct.pack_into("<I", data, 1856 + (count - 1) * 152 + 32, count)
            struct.pack_into("<I", data, 4896, count)
            struct.pack_into("<I", data, 7624, 17)
            struct.pack_into("<5I", data, 1116, 5, 1, 2, 4500, 2)
            result = wire.snapshot(peer_with(data))
            self.assertEqual((len(result[4]), result[4][-1][8], result[5][0]), (count,) * 3)
            self.assertEqual((result[9][0], result[10]), (17, {0: (5, 1, 2, 4500, 2)}))

    def test_five_fan_paths_and_returning_patrol(self):
        data = packet(1, 1, 0)
        self.assertEqual((wire.CONTACT_OFFSET, wire.CONTACT.size), (1856, 152))
        # M4 Overlord, all five bolts hot. Keep the drop and cargo separate.
        struct.pack_into("<I", data, 96, 3)
        base = 1856 + 3 * 152
        struct.pack_into("<3I", data, base + 32, 4, 8, 77)
        struct.pack_into("<I18fII", data, base + 68, 31, *range(18), 42, 0)
        contact = wire.snapshot(peer_with(data))[4][3]
        self.assertEqual(contact[17:33], (31, *range(15)))
        self.assertEqual(contact[33:], (15, 16, 17, 42, 0))
        struct.pack_into("<I", data, base + 68, 32)
        with self.assertRaises(ValueError):
            wire.snapshot(peer_with(data))
        struct.pack_into("<I", data, base + 68, 0)
        struct.pack_into("<f", data, base + 28, 12)
        struct.pack_into("<I", data, base + 148, 1)
        self.assertEqual(wire.snapshot(peer_with(data))[4][3][36:], (42, 1))
        for at, value in ((44, 1), (48, 1), (52, 1), (56, 1), (68, 1), (148, 2)):
            invalid = bytearray(data)
            struct.pack_into("<I", invalid, base + at, value)
            with self.assertRaises(ValueError):
                wire.snapshot(peer_with(invalid))
        struct.pack_into("<f", data, base + 128, float("nan"))
        with self.assertRaises(ValueError):
            wire.snapshot(peer_with(data))

    def test_isolated_clients_turn_and_send_three_inputs_per_snapshot(self):
        peers = [peer_with(packet(i, 3, 7000), packet(i, 6, 1000)) for i in range(3, 11)]
        self.assertEqual(self.run_traffic(peers), set(range(3, 11)))
        keys = set()
        for peer in peers:
            peer.__exit__.assert_called_once()
            sent = b"".join(call.args[0] for call in peer.sendall.call_args_list)
            key = struct.unpack_from("<III16s", sent, wire.INPUT.size)[3]
            keys.add(key)
            self.assertEqual(sent, b"".join(
                wire.command(key, wire.VERSION, i, 1 if i <= 3 or i > 6 else -1, 0, 0, 0, 0, 0, 0, 0)
                for i in range(1, 10)))
        self.assertEqual(len(keys), 8)

    def test_all_eight_must_move_during_full_combat(self):
        for bad in (packet(10, 6, 1400), packet(10, 3, 5000), packet(10, 6, 5000, hull=4000),
                    packet(10, 6, 5000, hull=0), packet(3, 6, 5000, count=9)):
            peers = [peer_with(packet(i, 3, 0), packet(i, 6, 5000)) for i in range(3, 11)]
            owner = wire.HEADER.unpack_from(bad)[1]
            peers[owner - 3].recv.side_effect = [packet(owner, 3, 0), bad]
            with self.assertRaisesRegex(RuntimeError, "combat movement"):
                self.run_traffic(peers)
            for peer in peers:
                peer.__exit__.assert_called_once()

    def test_partial_connect_disconnect_and_timeout_close_peers(self):
        for failure, error in (("connect", OSError), ("disconnect", ConnectionError), ("timeout", TimeoutError)):
            peers = [peer_with(packet(i, 3, 0)) for i in range(3, 11)]
            if failure == "connect":
                peers = [*peers[:3], OSError()]
            if failure == "disconnect":
                peers[0].recv.side_effect = [b""]
            # Eight connects, header fragment, then the deadline passes.
            with patch.object(wire.time, "monotonic", side_effect=[0] * 9 + [2]), self.assertRaises(error):
                self.run_traffic(peers, 1)
            for peer in peers:
                if not isinstance(peer, OSError):
                    peer.__exit__.assert_called_once()


class PairSamplingTest(unittest.TestCase):
    def test_only_bounded_check_can_request_ten(self):
        with patch.object(trial, "fly_pair") as run:
            for extra, expected in (([], 2), (["--pilots", "10"], 10)):
                with patch.object(trial.sys, "argv", ["trial.py", "check-pair", *extra]):
                    trial.main()
                run.assert_called_with("127.0.0.1:7777", testing=True, pilots=expected, network=None)
            for task, count in (("play-pair", "10"), ("check-pair", "9")):
                with patch.object(trial.sys, "argv", ["trial.py", task, "--pilots", count]), \
                        patch.object(trial.sys, "stderr"), self.assertRaises(SystemExit):
                    trial.main()

    def test_pair_network_is_opt_in_and_loopback_only(self):
        for wingman in (True, False):
            args = trial.pair_command("127.0.0.1:7777", Path("test"), wingman, True)
            self.assertFalse(any(str(arg).startswith("-DorbitNet") for arg in args))
            args = trial.pair_command("127.0.0.1:7777", Path("test"), wingman, True, network="impaired")
            for arg in ("-DorbitNetStats", "-DorbitNetLag=120", "-DorbitNetJitter=30", "-DorbitNetStall=37"):
                self.assertIn(arg, args)
        with patch.object(trial, "require_package") as package:
            for endpoint in ("192.0.2.1:7777", "127.0.0.1:0", "127.0.0.1:65536", "127.0.0.1:9:1"):
                with self.assertRaises(ValueError):
                    trial.fly_pair(endpoint, True, network="impaired")
            with self.assertRaises(ValueError):
                trial.fly_pair("127.0.0.1:7777", False, network="baseline")
            package.assert_not_called()
        with patch.object(trial, "fly_pair") as run:
            with patch.object(trial.sys, "argv", ["trial.py", "check-pair", "--network", "impaired"]):
                trial.main()
            run.assert_called_once_with("127.0.0.1:7777", testing=True, pilots=2, network="impaired")
            with patch.object(trial.sys, "argv", ["trial.py", "play-pair", "--network", "impaired"]), \
                    patch.object(trial.sys, "stderr"), self.assertRaises(SystemExit):
                trial.main()

    def test_network_receipts_require_delay_and_visible_remote_samples(self):
        receipt = ("DORBIT_NETWORK pilot=2 lag=120 jitter=30 stall=37 snapshots=212 acks=201 "
                   "mean_ack_ms=163.20 max_jitter_ms=87.22 peak_pending=12 max_correction_m=0.28 "
                   "snaps=0 remote_samples=532 max_gap_m=2.92 stalls_up=10 stalls_down=5")
        with patch("builtins.print"):
            trial.check_network_log(receipt, 2, "Player", "impaired")
            for bad in (receipt * 2, receipt.replace("pilot=2", "pilot=3"), receipt.replace("up=10", "up=0"),
                        receipt.replace("163.20", "22.01"), receipt.replace("87.22", "2.01"),
                        receipt.replace("532", "0"), receipt.replace("pending=12", "pending=120")):
                with self.assertRaises(RuntimeError):
                    trial.check_network_log(bad, 2, "Player", "impaired")
            normal = ("DORBIT_NETWORK pilot=1 lag=0 jitter=0 stall=0 snapshots=212 acks=201 "
                      "mean_ack_ms=33.20 max_jitter_ms=10.22 peak_pending=4 max_correction_m=0.18 "
                      "snaps=0 remote_samples=0 max_gap_m=0.00 stalls_up=0 stalls_down=0")
            trial.check_network_log(normal, 1, "Wingman", "baseline")
            with self.assertRaises(RuntimeError):
                trial.check_network_log(normal, 1, "Wingman", "impaired")

    def test_traffic_failure_stops_both_private_jobs(self):
        with tempfile.TemporaryDirectory() as root, patch.object(trial, "SAVED", Path(root)), \
                patch.object(trial, "require_package"), patch.object(trial.time, "time_ns", return_value=1):
            session = Path(root) / "Pair-1"
            wingman, player = MagicMock(), MagicMock()
            for process in wingman, player:
                process.poll.return_value = None

            def start(args, **kwargs):
                self.assertNotIn("DORBIT_PILOT_FILE", kwargs["env"])
                self.assertIn(trial.REPO / "tools/background.py", args)
                self.assertIn("-DorbitTenPilots", args)
                self.assertNotIn("-UseFixedTimeStep", args)
                if "-DorbitWingman" in args:
                    (session / "Wingman.log").write_text("Joined as pilot 1")
                    return wingman
                self.assertIn("-RenderOffscreen", args)
                self.assertIn(trial.PAIR_GRAPHICS, args)
                (session / "Formation.png").touch()
                return player

            with patch.dict(trial.os.environ, DORBIT_PILOT_FILE="unused.pilot.json"), \
                    patch.object(trial.subprocess, "Popen", side_effect=start), \
                    patch.object(wire, "fly_traffic", side_effect=ConnectionError), self.assertRaises(ConnectionError):
                trial.fly_pair("127.0.0.1:7777", testing=True, pilots=10)
            for process in wingman, player:
                process.terminate.assert_called_once()
                process.wait.assert_called_once_with(timeout=10)

    def test_pair_requires_distinct_ids_full_hunt_and_frame_distribution(self):
        with tempfile.TemporaryDirectory() as root, patch.object(trial, "check_capture"), patch("builtins.print"):
            session = Path(root)
            player = session / "Player.log"
            for pilots in (2, 10):
                traffic = set(range(3, pilots + 1))
                for role, pilot in (("Player", 2), ("Wingman", 1)):
                    lines = ("Joined as pilot 11\n" if role == "Player" else "") + (
                        f"Joined as pilot {pilot}\nDORBIT_PAIR_OK pilot={pilot} pilots={pilots}\n"
                        f"DORBIT_HUNT_OK pilot={pilot} share=750 shots=24 rounds=9952 pilots={pilots} remote_pulse=1 remote_rocket=1\n")
                    if role == "Player":
                        lines += ("DORBIT_RETURN_OK pilot=2\nDORBIT_PAIR_FPS 50.0 frames=500 mean_ms=20.0 "
                                  "p95_ms=25.0 p99_ms=40.0 worst_ms=55.0 hitches_gt50ms=1\n")
                    (session / f"{role}.log").write_text(lines)
                trial.check_pair_logs(session, 0, pilots, traffic)
                original = player.read_text()
                for bad in (original.replace("p99_ms", "missing"), original.replace("9952 pilots=", "9952 missing="),
                            original.replace("remote_pulse=1", "remote_pulse=0"),
                            original.replace("remote_rocket=1", "remote_rocket=0"),
                            original.replace("pilot=2", "pilot=1")):
                    player.write_text(bad)
                    with self.assertRaises(RuntimeError):
                        trial.check_pair_logs(session, 0, pilots, traffic)
