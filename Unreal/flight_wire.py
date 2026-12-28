"""Private flight records shared by the disposable server tests and check-pair."""
from contextlib import ExitStack
import os
import socket
import struct
import time


VERSION = 0x15425244
INPUT = struct.Struct("<IIbbbBffII")
HEADER = struct.Struct("<III")
SHIP = struct.Struct("<I10f13I")
ENCOUNTER = struct.Struct("<13f51I3f33I24BI" + "14I2H" * 3 + "12B66I")
CONTACT = struct.Struct("<8f10I12fI")
TARGETS = struct.Struct("<4I")
# Tern I total, active hull, owned mask, recipient, extended slots and twelve parked loadouts.
YARD = struct.Struct("<4I11I9I" + "54I" * 12)
CAMPAIGN = struct.Struct("<4BIHBB")
ROLL_CALL = struct.Struct("<b7Bb3B")
GATE = struct.Struct("<18I")
CAPACITY = 10
VIEW_OFFSET = HEADER.size + SHIP.size * CAPACITY
CONTACT_OFFSET = VIEW_OFFSET + ENCOUNTER.size
TARGET_OFFSET = CONTACT_OFFSET + 20 * CONTACT.size
YARD_OFFSET = TARGET_OFFSET + TARGETS.size
STORY_OFFSET = YARD_OFFSET + YARD.size
JOBS_OFFSET = STORY_OFFSET + CAMPAIGN.size
GATE_OFFSET = JOBS_OFFSET + ROLL_CALL.size
SNAPSHOT_SIZE = GATE_OFFSET + GATE.size


def command(key, *args, fire=0, encounter=0, life=0, action=0, request=0, transaction=0,
            pulse=0, weapon=0, press=0, batches=1, manifest=(0,) * 8, target=1, rocket_target=1,
            rocket_life=None):
    return INPUT.pack(*args) + struct.pack(
        "<III16s7I8I3I", fire, encounter, life, key, action, request, transaction,
        pulse, weapon, press, batches, *manifest, target, rocket_target,
        encounter if rocket_life is None else rocket_life)


def snapshot(peer, deadline=None):
    packet = bytearray()
    while len(packet) < SNAPSHOT_SIZE:
        if deadline is not None and time.monotonic() >= deadline:
            raise TimeoutError("Timed out during ten-pilot flight")
        part = peer.recv(SNAPSHOT_SIZE - len(packet))
        if not part:
            raise ConnectionError("Flight server closed the connection early")
        packet.extend(part)
    version, owner, ack = HEADER.unpack_from(packet)
    if version != VERSION:
        raise ValueError(f"Unexpected flight protocol {version:#x}")
    ships = {record[0]: record[1:] for record in SHIP.iter_unpack(packet[HEADER.size:VIEW_OFFSET]) if record[0]}
    if owner not in ships:
        raise ValueError("Missing pilot in flight snapshot")
    count = {4: 13, 5: 16, 6: 20}.get(ships[owner][20], 5)
    contacts = list(CONTACT.iter_unpack(packet[CONTACT_OFFSET:CONTACT_OFFSET + count * CONTACT.size]))
    targets = TARGETS.unpack_from(packet, TARGET_OFFSET)
    yard = YARD.unpack_from(packet, YARD_OFFSET)
    campaign = CAMPAIGN.unpack_from(packet, STORY_OFFSET)
    jobs = ROLL_CALL.unpack_from(packet, JOBS_OFFSET)
    gate = GATE.unpack_from(packet, GATE_OFFSET)
    return owner, ack, ships, ENCOUNTER.unpack_from(packet, VIEW_OFFSET), contacts, targets, yard, campaign, jobs, gate


class TrafficPilot:
    def __init__(self, peer, index):
        self.peer = peer
        self.key = os.urandom(16)
        self.owner = self.sequence = self.ack = 0
        self.forward = 1
        self.turn_at = 4500 + 300 * index
        self.low = self.high = None
        self.send()

    def send(self):
        # One batch per 20 Hz snapshot, one ordinary input per 60 Hz tick.
        self.peer.sendall(b"".join(command(self.key, VERSION, self.sequence + i, self.forward,
                                           0, 0, 0, 0, 0, 0, 0) for i in (1, 2, 3)))
        self.sequence += 3

    def update(self, deadline):
        owner, ack, ships, view, *_ = snapshot(self.peer, deadline)
        if (self.owner and owner != self.owner) or not self.ack <= ack <= self.sequence:
            raise RuntimeError("Unexpected traffic pilot or input acknowledgement")
        self.owner = owner
        x = ships[owner][0]
        # Shuttle on the upper spawn lanes inside station protection. Never fire.
        if x >= self.turn_at:
            self.forward = -1
        elif x <= 1000:
            self.forward = 1
        # Only credit acknowledged movement while the Sentinel is hurt but alive.
        hull = view[10]
        if 0 < hull < 4000 and len(ships) == CAPACITY and ack > self.ack:
            self.low = x if self.low is None else min(self.low, x)
            self.high = x if self.high is None else max(self.high, x)
        self.ack = ack
        self.send()


def fly_traffic(endpoint, player, deadline):
    host, port = endpoint.split(":")
    with ExitStack() as stack:
        pilots = []
        for i in range(CAPACITY - 2):
            if time.monotonic() >= deadline:
                raise TimeoutError("Timed out connecting traffic pilots")
            peer = stack.enter_context(socket.create_connection((host, int(port)), timeout=4))
            peer.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            pilots.append(TrafficPilot(peer, i))
        # The authority publishes all peers together. Block on the sockets
        # instead of running eight polling loops alongside the rendered game.
        while player.poll() is None:
            for pilot in pilots:
                pilot.update(deadline)
        if player.returncode:
            raise RuntimeError(f"Player exited with code {player.returncode}")
        for pilot in pilots:
            if pilot.low is None or pilot.high - pilot.low < 1500:
                raise RuntimeError(f"Missing ten-pilot combat movement for traffic pilot {pilot.owner}")
        return {pilot.owner for pilot in pilots}
