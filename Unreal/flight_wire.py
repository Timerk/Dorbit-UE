"""Private flight records shared by the disposable server tests and check-pair."""
from contextlib import ExitStack
import math
import os
import socket
import struct
import time


VERSION = 0x21425244
INPUT = struct.Struct("<IIbbbBffII")
HEADER = struct.Struct("<III")
SHIP = struct.Struct("<I10f13I")
ENCOUNTER = struct.Struct("<13f51I3f33I24BI" + "14I2H" * 3 + "12B66I")
# v29 adds the two outer fan bolts and a final withdrawal flag per contact.
# Mask 17 indexes five XYZ triples at 18:33. Drop, cargo and return follow.
CONTACT = struct.Struct("<8f10I18f2I")
TARGETS = struct.Struct("<4I")
# Tern I total, active hull, owned mask, recipient, extended slots and twelve parked loadouts.
YARD = struct.Struct("<4I11I9I" + "54I" * 12)
CAMPAIGN = struct.Struct("<4BIHBB")
ROLL_CALL = struct.Struct("<b7Bb3B")
GATE = struct.Struct("<18I")
TRADE = struct.Struct("<12II12HI12H10I")
CAPACITY = 10
VIEW_OFFSET = HEADER.size + SHIP.size * CAPACITY
CONTACT_OFFSET = VIEW_OFFSET + ENCOUNTER.size
TARGET_OFFSET = CONTACT_OFFSET + 20 * CONTACT.size
YARD_OFFSET = TARGET_OFFSET + TARGETS.size
STORY_OFFSET = YARD_OFFSET + YARD.size
JOBS_OFFSET = STORY_OFFSET + CAMPAIGN.size
GATE_OFFSET = JOBS_OFFSET + ROLL_CALL.size
HUNTS_OFFSET = GATE_OFFSET + GATE.size
HUNTS = struct.Struct("<3I5I5I")
TRADE_OFFSET = HUNTS_OFFSET + HUNTS.size
FIELD_LOG = struct.Struct("<13I8BbBH")
FIELD_OFFSET = TRADE_OFFSET + TRADE.size
# Per hull, 15 laser grades then 15 generator grades. Stored quantities
# follow in model order with twenty path/level combinations per model.
ENGINEERING_OFFSET = FIELD_OFFSET + FIELD_LOG.size
ENGINEERING = struct.Struct("<360B380I")
ASSAULT = struct.Struct("<8B2H8B")
ASSAULT_OFFSET = ENGINEERING_OFFSET + ENGINEERING.size
UTILITIES_OFFSET = ASSAULT_OFFSET + ASSAULT.size
UTILITIES = struct.Struct("<4I48B")
# v30 adds the owner's individual trajectories and Foundry transit flag.
PROJECTILE = struct.Struct("<3fIIHBB")
PROJECTILE_OFFSET = UTILITIES_OFFSET + UTILITIES.size
PREMIUM_OFFSET = PROJECTILE_OFFSET + 20 * PROJECTILE.size
DROP_OFFSET = PREMIUM_OFFSET + 4
DROPS = struct.Struct("<20BI")
SIGNAL_OFFSET = DROP_OFFSET + DROPS.size
SIGNALS = struct.Struct("<22I18f")  # Tick, warning serials, locked contact, origin and five lane ends.
SOURCE = struct.Struct("<2I")
EVENT = struct.Struct("<3I4B6f")
ROCKET_TIPS = struct.Struct("<18f")
SOURCE_SIZE = SOURCE.size + 3 * EVENT.size + ROCKET_TIPS.size
CONTROLLER_OFFSET = SIGNAL_OFFSET + SIGNALS.size + CAPACITY * SOURCE_SIZE
CONTROLLERS = struct.Struct("<7I")
SNAPSHOT_SIZE = CONTROLLER_OFFSET + CONTROLLERS.size


def command(key, *args, fire=0, encounter=0, life=0, action=0, request=0, transaction=0,
            pulse=0, weapon=0, press=0, batches=1, manifest=(0,) * 8, target=1, rocket_target=1,
            rocket_life=None):
    return INPUT.pack(*args) + struct.pack(
        "<III16s7I8I3I", fire, encounter, life, key, action, request, transaction,
        pulse, weapon, press, batches, *manifest, target, rocket_target,
        encounter if rocket_life is None else rocket_life)


def combat_signals(packet, contacts, owner):
    fields = SIGNALS.unpack_from(packet, SIGNAL_OFFSET)
    tick, locked = fields[0], fields[21]
    # Species IDs from MapOneContacts.h. The Custodian tracks the pilot
    # throughout its burst and can warn alongside a committed path.
    path = 0
    for index, unit in enumerate(contacts, 1):
        species, life, respawn, target, phase, warning = unit[9:15]
        if not warning:
            continue
        if (unit[8] != index or not life or respawn or unit[37] or target != owner or
                phase not in (1, 2) or species in (9, 10, 12, 22) or species > 22):
            raise ValueError("Invalid attack warning")
        if phase == 2:
            if warning > 24 or (species != 11 and path):
                raise ValueError("Invalid locked warning")
            if species != 11:
                path = index
    if locked != path or not all(math.isfinite(x) for x in fields[22:]):
        raise ValueError("Invalid locked path")
    active = {}
    for slot in range(CAPACITY):
        start = SIGNAL_OFFSET + SIGNALS.size + slot * SOURCE_SIZE
        shooter, life = SOURCE.unpack_from(packet, start)
        ship = SHIP.unpack_from(packet, HEADER.size + slot * SHIP.size)
        if shooter and (shooter != ship[0] or life != ship[16] or ship[18] or ship[19]):
            raise ValueError("Invalid weapon source")
        start += SOURCE.size
        events = []
        for channel in range(3):
            event = EVENT.unpack_from(packet, start)
            start += EVENT.size
            _, fired, encounter, target, ammo, count, mask = event[:7]
            if not all(math.isfinite(x) for x in event[7:]):
                raise ValueError("Invalid weapon path")
            if target:
                if (not shooter or target > len(contacts) or not encounter or contacts[target - 1][10] != encounter or
                        contacts[target - 1][8] != target or contacts[target - 1][37] or (mask and contacts[target - 1][11]) or
                        not 1 <= count <= (5 if channel == 2 else 1) or mask >= 1 << count or (not channel and mask) or
                        ammo not in (range(4, 6) if channel == 2 else range(4)) or
                        ((tick - fired) & 0xFFFFFFFF) > (480 if mask else 120 if shooter == owner and not channel else 10)):
                    raise ValueError("Invalid weapon event")
            elif count or mask:
                raise ValueError("Missing weapon target")
            events.append(event)
        tips = ROCKET_TIPS.unpack_from(packet, start)
        if not all(math.isfinite(x) for x in tips):
            raise ValueError("Invalid rocket tips")
        if shooter:
            active[shooter] = life, events, tips
    return fields, active


def snapshot(peer, deadline=None, *, engineering=False, utilities=False, projectiles=False, premium=False,
             drops=False, signals=False, controllers=False):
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
    count = {4: 13, 5: 16, 6: 20}.get(ships[owner][20], 7)
    if not ships[owner][20] and struct.unpack_from("<I", packet, CONTACT_OFFSET + 7 * CONTACT.size + 32)[0]:
        count = 19
    contacts = list(CONTACT.iter_unpack(packet[CONTACT_OFFSET:CONTACT_OFFSET + count * CONTACT.size]))
    for index, unit in enumerate(contacts):
        returning = unit[37]
        if unit[17] >= 32 or not all(math.isfinite(value) for value in unit[18:33]):
            raise ValueError("Invalid incoming bolts")
        if returning and (returning != 1 or index >= 5 or ships[owner][20] in (4, 5, 6) or
                          unit[8] != index + 1 or not unit[10] or not unit[7] > 0 or any(unit[11:15]) or unit[17]):
            raise ValueError("Invalid withdrawing patrol")
    targets = TARGETS.unpack_from(packet, TARGET_OFFSET)
    yard = YARD.unpack_from(packet, YARD_OFFSET)
    campaign = CAMPAIGN.unpack_from(packet, STORY_OFFSET)
    jobs = ROLL_CALL.unpack_from(packet, JOBS_OFFSET)
    view = ENCOUNTER.unpack_from(packet, VIEW_OFFSET)
    extra = HUNTS.unpack_from(packet, HUNTS_OFFSET)
    # The first run still occupies the original Sentinel words.
    runs = view[36:41], extra[3:8], extra[8:]
    hunts = {kind: terms for kind, terms in zip(extra[:3], runs) if terms[0]}
    gate = GATE.unpack_from(packet, GATE_OFFSET)
    trade = TRADE.unpack_from(packet, TRADE_OFFSET)
    field = FIELD_LOG.unpack_from(packet, FIELD_OFFSET)
    if field[12] > 31 or field[-1] or campaign[-1] > 64:
        raise ValueError("Invalid expedition or campaign record")
    grades = ENGINEERING.unpack_from(packet, ENGINEERING_OFFSET)
    if max(grades[:360]) > 20 or max(grades[360:]) > 2_000_000_000:
        raise ValueError("Invalid engineering record")
    assault = ASSAULT.unpack_from(packet, ASSAULT_OFFSET)
    limits = (6, 4, 5, 7, 3, 6, 12, 15, 180, 600, 100, 100, 100, 100, 100, 100, 1, 1)
    if any(value > limit for value, limit in zip(assault, limits)):
        raise ValueError("Invalid Outpost assault record")
    active = view[62]
    if active > 20:
        raise ValueError("Too many rockets")
    shots = []
    for i in range(active):
        shot = PROJECTILE.unpack_from(packet, PROJECTILE_OFFSET + i * PROJECTILE.size)
        target, life, age, index, width = shot[3:]
        if (not all(math.isfinite(v) for v in shot[:3]) or not 1 <= target <= count or not life or
                age > 480 or not index < width <= 5):
            raise ValueError("Invalid rocket trajectory")
        shots.append(shot)
    flag, = struct.unpack_from("<I", packet, PREMIUM_OFFSET)
    if flag > 1:
        raise ValueError("Invalid transport flag")
    # The release rehearsal also reads v30 stores through the old server.
    if VERSION >= 0x1F425244:
        parts = DROPS.unpack_from(packet, DROP_OFFSET)
        for i, mask in enumerate(parts[:-1]):
            if mask and (mask > 7 or ships[owner][20] not in (1, 2, 3) or i >= count or not contacts[i][36]):
                raise ValueError("Invalid gate part drop")
        if parts[-1] > 2 or (parts[-1] and gate[9]):
            raise ValueError("Invalid gate closure")
    elif drops:
        raise ValueError("No gate drop record on this protocol")
    if VERSION >= 0x20425244:
        combat = combat_signals(packet, contacts, owner)
    elif signals:
        raise ValueError("No combat signals on this protocol")
    if VERSION >= 0x21425244:
        stored = CONTROLLERS.unpack_from(packet, CONTROLLER_OFFSET)
        amounts = UTILITIES.unpack_from(packet, UTILITIES_OFFSET)
        # Active Watchdog ownership and fit, then twelve parked loadouts.
        watchdogs, _, fitted = struct.unpack_from("<3I", packet, VIEW_OFFSET + 628)
        parked = sum(yard[24 + 40::54])
        fittings = amounts[4::4]
        if (max(stored) > 2_000_000_000 or stored[0] + fitted + parked > watchdogs or
                sum(stored[1:6]) + sum(bool(f & 4) for f in fittings) > amounts[2] or
                stored[6] + sum(bool(f & 8) for f in fittings) > amounts[3]):
            raise ValueError("Invalid stored controller counts")
    elif controllers:
        raise ValueError("No stored controller record on this protocol")
    result = owner, ack, ships, view, contacts, targets, yard, campaign, jobs, gate, hunts, trade, field, assault
    if engineering:
        result += (grades,)
    if utilities:
        result += (UTILITIES.unpack_from(packet, UTILITIES_OFFSET),)
    if projectiles:
        result += (shots,)
    if premium:
        result += (flag,)
    if drops:
        result += (parts,)
    if signals:
        result += (combat,)
    if controllers:
        result += (stored,)
    return result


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
