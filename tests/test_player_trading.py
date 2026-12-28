"""Private three-connection trade round trips against a disposable Linux authority."""
import os
import socket
import struct
import time
import unittest

from Unreal import flight_wire as wire


ENDPOINT = os.getenv("DORBIT_TEST_ENDPOINT")
LIST, INVITE, JOIN, OFFER, CONFIRM, CANCEL = range(600, 606)


class Pilot:
    def __init__(self, case, key=None):
        host, port = ENDPOINT.split(":")
        self.peer = socket.create_connection((host, int(port)), timeout=4)
        case.addCleanup(self.peer.close)
        self.key = key or os.urandom(16)
        self.sequence = self.request = 0
        self.send()

    def read(self, test):
        deadline = time.monotonic() + 4
        while time.monotonic() < deadline:
            (self.id, _, _, self.view, _, _, self.yard, self.campaign, self.jobs,
             self.gate, self.hunts, trade, self.field, _) = wire.snapshot(self.peer)
            self.token = trade[:4]
            (self.version, self.partner, self.invitation, self.joined, self.confirmed,
             self.other_confirmed, self.seconds, self.result) = trade[4:12]
            self.own = trade[12], tuple(filter(None, trade[13:25]))
            self.other = trade[25], tuple(filter(None, trade[26:38]))
            self.candidates = tuple(filter(None, trade[38:]))
            self.credits, self.stored, self.revision = self.view[17], self.view[30], self.view[32]
            if test():
                return
        raise AssertionError((self.id, self.view[32:35], trade))

    def send(self, action=0, peer=0, credits=0, items=(), reviewed=None, life=0, replay=False):
        self.sequence += 1
        if action and not replay:
            self.request += 1
        data = (0,) * 8
        transaction = 0
        batches = 1
        if action == INVITE:
            data = (peer,) + (0,) * 7
        elif action > INVITE:
            token, transaction = reviewed or (self.token, self.version)
            low = bytes(code & 255 for code in items)
            batches += sum((code >> 8) << i for i, code in enumerate(items))
            data = token + (credits,) + struct.unpack("<3I", low.ljust(12, b"\0"))
        elif action and action < LIST:
            transaction = self.revision + 1
        self.peer.sendall(wire.command(self.key, wire.VERSION, self.sequence, 0, 0, 0, 0, 0, 0, 0, 0,
                                       life=life, action=action, request=self.request,
                                       transaction=transaction, manifest=data, batches=batches))
        self.read(lambda: self.view[33] == self.request)

    def close(self):
        self.peer.shutdown(socket.SHUT_WR)
        while self.peer.recv(8192):
            pass
        self.peer.close()


@unittest.skipUnless(ENDPOINT, "Set DORBIT_TEST_ENDPOINT to an empty disposable flight server")
class PlayerTradingTest(unittest.TestCase):
    def begin(self, a, b):
        a.send(INVITE, peer=b.id)
        b.read(lambda: b.partner == a.id)
        self.assertEqual((a.partner, a.invitation, b.invitation), (b.id, a.request, 0))
        self.assertTrue(any(a.token))
        self.assertEqual(a.token, b.token)
        self.assertTrue(0 < a.seconds <= 120)
        a.send(JOIN)
        self.assertFalse(a.joined)
        b.send(JOIN)
        a.read(lambda: a.joined)
        self.assertEqual((a.version, b.version), (1, 1))

    def test_private_exchange_edits_and_reconnect(self):
        a, b, outsider = (Pilot(self) for _ in range(3))
        a.send(2)  # stored Tern I
        b.send(123)  # stored Vector I
        self.assertEqual((a.credits, b.credits), (8000, 16000))
        a.send(LIST)
        self.assertEqual(set(a.candidates), {b.id, outsider.id})
        a.send(INVITE, peer=a.id)
        self.assertFalse(a.partner)
        self.begin(a, b)
        outsider.send(INVITE, peer=a.id)
        self.assertFalse(outsider.partner)
        a.send(OFFER, items=(1, 1))  # second unit still fitted
        self.assertEqual(a.own, (0, ()))
        # 257 shares its low byte with the stored Tern I. The ninth bit must survive.
        for amount, items in ((8001, ()), (0, (0, 1)), (0, (29,)), (0, (257,))):
            a.send(OFFER, credits=amount, items=items)
            self.assertEqual((a.version, a.own), (1, (0, ())))
        a.send(OFFER, credits=100, items=(1,))
        b.read(lambda: b.version == 2)
        self.assertEqual(b.other, (100, (1,)))
        b.send(OFFER, credits=30, items=(13,))
        a.read(lambda: a.version == 3)
        reviewed = a.token, a.version
        outsider.send(CONFIRM, reviewed=reviewed)
        self.assertFalse(any(outsider.token) or outsider.partner or outsider.candidates)
        self.assertEqual((outsider.own, outsider.other), ((0, ()), (0, ())))
        a.send(CONFIRM)
        self.assertTrue(a.confirmed)
        self.assertEqual((a.credits, a.stored, a.revision), (8000, 1, 1))
        b.read(lambda: b.other_confirmed)
        b.send(OFFER, credits=31, items=(13,))
        self.assertFalse(b.confirmed or b.other_confirmed)
        a.send(CONFIRM, reviewed=reviewed)
        self.assertFalse(a.confirmed)
        self.assertEqual(a.other, (31, (13,)))
        a.send(CONFIRM, life=5)
        self.assertFalse(a.confirmed)
        a.send(CONFIRM)
        reviewed = a.token, a.version
        b.send(CONFIRM)
        a.read(lambda: not a.partner)
        self.assertEqual((a.result, b.result, b.partner), (1, 1, 0))
        self.assertEqual((a.credits, b.credits, a.stored, b.stored), (7931, 16069, 0, 1))
        self.assertEqual((a.revision, b.revision), (3, 3))
        a.send(CANCEL, reviewed=reviewed)
        self.assertEqual((a.result, a.revision, a.credits), (1, 3, 7931))
        a.send(CONFIRM, reviewed=reviewed)
        self.assertEqual((a.revision, a.credits), (3, 7931))
        a.close()
        b.close()
        a, b = Pilot(self, a.key), Pilot(self, b.key)
        self.assertEqual((a.credits, b.credits, a.stored, b.stored), (7931, 16069, 0, 1))
        a.send(130 + 2 * 14 + 7)  # fit the received Vector I in empty slot 3
        self.assertEqual((a.revision, a.view[34]), (4, 0))
        self.begin(a, b)
        a.send(CONFIRM, reviewed=reviewed)
        self.assertFalse(a.confirmed)
        b.send(CANCEL)
        a.read(lambda: not a.partner)
        self.assertEqual(a.result, 2)

    def test_private_progress_during_trade(self):
        a, b, outsider = (Pilot(self) for _ in range(3))
        for action in (540, 541, 551, 512, 530):
            a.send(action)
            # A station order starts a six-tick cooldown. Two more snapshots
            # span six authority ticks even on a local socket.
            a.read(lambda: True)
            a.read(lambda: True)
        self.assertEqual((a.revision, a.jobs[0], set(a.hunts)), (5, 2, {0, 1, 11}))
        self.assertNotEqual(a.gate, b.gate)
        before = a.jobs, a.gate, a.hunts
        self.begin(a, b)
        a.send(OFFER, credits=25)
        b.read(lambda: b.version == 2)
        outsider.send(LIST)
        for peer in (b, outsider):
            self.assertEqual((peer.jobs[0], peer.hunts), (-1, {}))
            self.assertNotEqual(peer.gate, a.gate)
        self.assertFalse(any(outsider.token) or outsider.partner or outsider.candidates)
        self.assertEqual((outsider.own, outsider.other), ((0, ()), (0, ())))
        a.send(CONFIRM)
        b.send(CONFIRM)
        a.read(lambda: not a.partner)
        self.assertEqual((a.result, a.credits, b.credits), (1, 17975, 18025))
        self.assertEqual((a.jobs, a.gate, a.hunts), before)
        a.close()
        resumed = Pilot(self, a.key)
        self.assertEqual((resumed.jobs, resumed.gate, resumed.hunts), before)
        self.assertEqual((resumed.revision, resumed.credits), (6, 17975))

    def test_disconnect_slot_reuse_and_one_sided_gift(self):
        a, b = Pilot(self), Pilot(self)
        self.begin(a, b)
        b.send(OFFER, credits=500)
        b.send(CONFIRM)
        a.read(lambda: a.other_confirmed)
        stale = b.token, b.version
        a.close()
        b.read(lambda: not b.partner)
        self.assertEqual((b.result, b.credits), (3, 18000))
        replacement = Pilot(self)
        self.assertNotEqual(a.id, replacement.id)
        self.assertFalse(replacement.partner or any(replacement.token))
        self.begin(replacement, b)
        b.send(CONFIRM, reviewed=stale)
        self.assertFalse(b.confirmed)
        b.send(OFFER, credits=12)
        replacement.read(lambda: replacement.other[0] == 12)
        replacement.send(CONFIRM)
        b.send(CONFIRM)
        replacement.read(lambda: not replacement.partner)
        self.assertEqual((b.credits, replacement.credits), (17988, 18012))
        self.assertEqual(Pilot(self, a.key).credits, 18000)
        self.begin(replacement, b)
        replacement.send(2)
        b.read(lambda: not b.partner)
        self.assertEqual((b.result, b.credits), (6, 17988))
