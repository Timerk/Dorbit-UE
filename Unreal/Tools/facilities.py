"""Shipyard, ark and relay modules for the outer sectors.

import_trial.py builds each one into /Game/Trial/Fac<Name>. Every module fills the
collision box SectorGeometry.h gives its piece, in Unreal axes (depth, width, height).
Fittings may stand a few metres proud. Preview the shapes with facility_kit alone.
"""
import math

from facility_kit import (CERAMIC, COPPER, DARK, DECK, GARDEN, GLASS, HAZARD, LAMP, PLATE, RADIATOR,
                          SCORCH, SERVICE, STEEL, Frame, Solid, add, between, paint, shade, unit)

VOID = (DARK, paint("0b0f14"))
IRON = (STEEL, paint("4a535b"))
BRIGHT = (STEEL, paint("8a939a"))
BRASS = (COPPER, paint("b4774a"))
STRIPE = (HAZARD, paint("d49a2a"))
SODIUM = (LAMP, paint("ffc27a"))
RED = (LAMP, paint("ff4a28"))
CYAN = (LAMP, paint("5fe9ff"))

# Ashfall: ochre cranes over soot-dark steel and faded naval grey.
OCHRE, ASH, SOOT = (PLATE, paint("a86c1f")), (PLATE, paint("8f9498")), (PLATE, paint("3b434b"))
PRIMER, SLATE, BONE = (PLATE, paint("8a3a22")), (PLATE, paint("59656f")), (PLATE, paint("b9b6ab"))
OFFICE = (GLASS, paint("ffb769"))
YARD = [SOOT, SLATE, SLATE, ASH]

# The ark: ivory hull plates in copper frames, with planted decks behind glass.
IVORY, CREAM, UMBER = (PLATE, paint("d6cebb")), (PLATE, paint("bfb6a2")), (PLATE, paint("6b4a3a"))
MOSS, TIN, PINE = (PLATE, paint("4f6a5c")), (PLATE, paint("6d7b7e")), (PLATE, paint("26343a"))
CABIN, GROVE, GROW = (GLASS, paint("ffd39a")), (GARDEN, paint("8fd06a")), (LAMP, paint("ffb35c"))
FLARE, DRAB = (PLATE, paint("c8561f")), (PLATE, paint("a5a598"))
ARK = [IVORY, IVORY, CREAM, DRAB]

# Meridian: glazed ceramic blades in dark sockets.
GLAZE, PALE, BASALT = (CERAMIC, paint("48616c")), (CERAMIC, paint("a9b4b5")), (PLATE, paint("3a4754"))
NODE = (LAMP, paint("7df3ff"))


def octagon(w, h, c):
    """A chamfered (y, z) section, counterclockwise."""
    w, h = w/2, h/2
    return [(w - c, -h), (w, -h + c), (w, h - c), (w - c, h), (-w + c, h), (-w, h - c), (-w, -h + c), (-w + c, -h)]


# Ashfall Shipyards

def yard_hall():
    """The dry dock. A half-built hull lies in the basin the cranes work over."""
    s, f = Solid(11), Frame()
    lift, lamps, back = f.at(0, 0, 0), SODIUM, (DARK, paint("151b21"))
    s.box(f, (0, 0, -35), (150, 772, 32), back, 1.)
    for side in (-1, 1):
        s.box(f, (side*64, 0, 1), (25, 772, 101), back, 1.2)
    s.box(f, (0, -254, 0), (128, 266, 100), back, 1.2)
    # Exterior bays. Each one does a different job, and the ribs carry the crane rails.
    bays, pitch = 18, 772/18
    for side, name in ((-1, "-x"), (1, "+x")):
        for i in range(bays):
            y = (i + .5)*pitch - 386
            w = f.wall(name, 76.5, 0, 0)
            along = side*y
            job = s.rng.choices("abcdef", (5, 4, 2, 3, 2, 2))[0]
            if job == "c":
                s.door(w.at(along, -16, 0), 31, 46, SLATE, OCHRE, lamps)
                s.clad(w.at(along, 23, 0), 36, 26, YARD, (12, 9))
                s.clad(w.at(along, -45, 0), 36, 10, YARD, (12, 10))
            elif job == "b":
                for row in range(3):
                    s.windows(w.at(along, 5 - 14*row, 0), 34, 9.5, OFFICE, ASH)
                s.clad(w.at(along, 24, 0), 36, 24, YARD, (18, 12))
                s.clad(w.at(along, -41, 0), 36, 17, YARD, (12, 8))
            elif job == "d":
                s.radiator(w.at(along, -2, 0), 34, 44, BRASS)
                s.clad(w.at(along, 29, 0), 36, 14, YARD, (12, 7))
                s.clad(w.at(along, -38, 0), 36, 22, YARD, (12, 11))
            elif job == "e":
                for k in range(3):
                    s.tank(w.p(along - 11 + 11*k, -40, 1), w.p(along - 11 + 11*k, 12, 1), 4.6, s.rng.choice([ASH, OCHRE, BONE]), IRON, 14)
                s.clad(w.at(along, 27, 0), 36, 18, YARD, (12, 9))
            else:
                s.clad(w.at(along, -7, 0), 36, 86, YARD if job == "a" else [SOOT, SLATE, PRIMER], (12, 9.5))
        for i in range(bays + 1):
            y = max(-385, min(385, i*pitch - 386))
            x = side*78
            s.box(f, (x, y, 0), (4.5, 5.5, 103), OCHRE if i % 3 == 0 else IRON, .5)
            s.box(f, (side*80.2, y, 0), (1.2, 8.5, 104), SLATE, .3)
            s.box(f, (x, y, 47), (7, 11, 9), SLATE, .8)
            s.box(f, (x, y, -46), (7, 11, 12), SOOT, .8)
        w = f.wall(name, 76.5)
        for i in range(bays):
            y = side*((i + .5)*pitch - 386)
            s.lamps(w.at(y, 35, 1.4), pitch - 9, lamps, 11., (6, 1., .5))
            s.walkway(w.at(y, 38, .5), pitch - 8, 5., IRON, OCHRE)
        s.pipes(w.at(0, -44, 3.5), 770, (1.7, 1.1), [BRASS, IRON], SLATE)
    # Basin walls, floor, and the beams that close it at rim level.
    for side, name in ((-1, "+x"), (1, "-x")):
        w = f.wall(name, -51.4)
        s.clad(w.at(-side*125, 14, 0), 494, 68, [SOOT, SLATE], (19, 11), .6, dict(plate=8, service=5, louvre=2, bare=2))
        for i in range(12):
            y = -100 + i*41.
            s.box(f, (side*50, y, 14), (3, 4, 70), IRON, .4)
            s.lamps(w.at(-side*(y + 20), 6, .8), 26, lamps, 13., (7, 1., .4))
    s.clad(f.wall("+z", -19, 125), 494, 100, [SOOT], (24, 20), .8, dict(plate=6, service=2))
    for i in range(12):
        y = -95 + i*41.
        s.truss(f.at(0, y, 47.5).turn("z", 0), 104, 6, 9, 9, OCHRE if i % 2 else IRON, IRON, 1.5)
        s.box(f, (0, y, 42.6), (70, 1.6, .5), lamps, 0.)
    yard_wreck(s, f)
    # The gate at the seaward end stands lower than the rim.
    s.door(f.wall("+y", 383, 0, -9), 98, 62, SLATE, IRON, RED)
    for side in (-1, 1):
        s.clad(f.wall("+y", 386, side*64, 0), 25, 98, YARD, (12, 10))
        s.box(f, (side*64, 387, 38), (20, 1.4, 5), RED, 0.)
    end = f.wall("-y", 387)
    s.door(end.at(-30, -8), 52, 60, SLATE, OCHRE, lamps)
    s.clad(end.at(-30, 36), 56, 26, YARD)
    for row in range(5):
        s.windows(end.at(40, 32 - row*13), 62, 9, OFFICE, ASH)
    s.clad(end.at(40, -40), 64, 18, YARD)
    # Quays with crane rails, bollards and stores.
    for side in (-1, 1):
        for x in (55.5, 74.5):
            s.box(f, (side*x, 125, 52.4), (1.1, 508, 1.), BRIGHT, .2)
        s.clad(f.wall("+z", 51.3, 125, -side*64), 508, 16, [SOOT, SLATE], (22, 8), .5, dict(plate=8, split=2, service=1), (.1, .3))
        for i in range(21):
            y = -110 + i*24
            s.lathe(f.at(side*53, y, 51), [(.9, 0), (.7, 1.6), (1.3, 1.8), (1.3, 2.6), (0, 2.8)], OCHRE, 8)
            if s.rng.random() < .33:
                s.crates(f.at(side*65, y, 51.4).turn("z", 90), 12.6, 10.4, 6.4, [PRIMER, OCHRE, SLATE, BONE])
    roof = f.wall("+z", 50.4, 0, 0)
    s.clad(roof.at(-338, 0), 90, 122, YARD, (18, 15), .6)
    for side in (-1, 1):
        s.clad(roof.at(-213, side*56), 140, 16, YARD, (18, 8))
    for i in range(3):
        g = f.at(-36 + 36*i, -350, 50)
        s.lathe(g, [(10, 0), (10, 5), (8.4, 7.5), (8.4, 6), (0, 6)], IRON, 20)
        for k in range(6):
            s.box(g.turn("z", 60*k), (4.2, 0, 6.6), (8, 1.3, .8), BRIGHT)
    # The underside is what the lower approach sees.
    belly = f.wall("-z", 51.2)
    s.clad(belly, 768, 146, [SOOT, SLATE, SOOT], (32, 24), .8, dict(plate=8, split=3, service=4, louvre=1))
    for i in range(19):
        s.box(f, (0, i*42.4 - 381.6, -51), (156, 5, 5), IRON if i % 2 else SLATE, .7)
    for x in (-46, 0, 46):
        s.box(f, (x, 0, -52), (4, 766, 4), SLATE, .6)
        s.lamps(belly.at(0, x + 6, 2), 700, RED if not x else lamps, 58., (9, 1.4, .5))
    return s


def yard_wreck(s, f):
    """A frigate in frame, plated from the stern. It never went back to the fleet."""
    stations = [(-88 + 10.6*i) for i in range(42)]
    shape = [(0., -13.), (.42, -12.), (.8, -4.), (1., 8.), (.98, 21.), (.8, 32.), (.5, 37.)]

    def half(y):
        t = (y + 88)/435
        return 40*min(1., .34 + 2.6*t)*(1. if t < .72 else max(.12, 1 - ((t - .72)/.28)**1.7))

    def spot(y, k, side):
        w, z = shape[k]
        return f.p(side*w*half(y), y, z*(1. if k < 3 or y < 200 else 1 - .22*(y - 200)/147))

    for i, y in enumerate(stations):
        plated = i < 17
        for side in (-1, 1):
            for k in range(len(shape) - 1):
                if plated or (side > 0 and i > 34 and k > 3):
                    if plated and i % 2:
                        continue
                s.beam(spot(y, k, side), spot(y, k + 1, side), 1.7, 1.2, PRIMER if i % 5 else BRIGHT, up=(0, 1, 0), over=.6)
        if i % 2 == 0 and not plated:
            s.beam(spot(y, 4, -1), spot(y, 4, 1), 1.2, 1.2, IRON, up=(0, 1, 0))
        if i + 1 < len(stations):
            n = stations[i + 1]
            s.box(f, (0, y + 5.3, -13.4), (3.4, 10.7, 2.4), IRON, .2)
            for side in (-1, 1):
                for k in (2, 4, 6):
                    s.beam(spot(y, k, side), spot(n, k, side), .9, .9, IRON)
                for k in range(len(shape) - 1):
                    chance = .97 if i < 13 else .75 if i < 17 else .10 if i < 27 else 0
                    if s.rng.random() < chance:
                        ink = s.rng.choices([PRIMER, SLATE, ASH, BONE], (6, 2, 3, 1))[0]
                        s.sheet([spot(y + .3, k, side), spot(n - .1, k, side), spot(n - .1, k + 1, side), spot(y + .3, k + 1, side)],
                                shade(ink, s.rng.uniform(.75, 1.15)))
        if i % 3 == 0:
            for side in (-1, 1):  # Keel blocks and shores.
                s.box(f, (side*7, y, -17), (4, 3, 5), OCHRE, .3)
    for i in range(9):  # Welders still at it.
        y = stations[18 + i*2]
        s.box(f, (s.rng.choice((-1, 1))*half(y)*.9, y, s.rng.uniform(4, 26)), (.9, .9, .9), (LAMP, paint("bfe6ff")))


def yard_tower():
    """Harbour control, stepped back toward a glazed bridge."""
    s, f = Solid(12), Frame()
    s.box(f, (0, 0, -20), (91, 135, 39), VOID, 1.5)
    s.box(f, (0, 0, 9), (80, 122, 26), VOID, 1.5)
    s.box(f, (0, 0, 28), (66, 106, 20), VOID, 1.5)
    for name, reach, width in (("+x", 45.5, 134), ("-x", 45.5, 134), ("+y", 67.5, 90), ("-y", 67.5, 90)):
        w = f.wall(name, reach)
        s.clad(w.at(0, -28), width - 4, 21, YARD, (14, 7))
        s.windows(w.at(0, -12), width - 8, 8, OFFICE, ASH)
        s.box(w, (0, -4.6, .5), (width, 3.4, 2.4), OCHRE, .5, "-z")
        w = f.wall(name, reach - 5.5)
        for row in range(2):
            s.windows(w.at(0, 14 - 9*row), width - 16, 6.4, OFFICE, ASH)
        s.railing(w.at(0, 0, 3), width - 11, OCHRE)
        w = f.wall(name, reach - 12.5)
        s.clad(w.at(0, 21.5), width - 30, 5, [ASH, BONE], (12, 5))
        s.railing(w.at(0, 23, 5), width - 24, OCHRE)
        # Bridge glass leans out over the basin.
        for i in range(max(3, int((width - 26)/9))):
            count = max(3, int((width - 26)/9))
            x = (i + .5 - count/2)*(width - 26)/count
            size = (width - 26)/count - .9
            s.quad([w.p(x - size/2, 25, .4), w.p(x + size/2, 25, .4), w.p(x + size/2, 34.5, 4.4), w.p(x - size/2, 34.5, 4.4)], OFFICE)
            s.beam(w.p(x - size/2 - .45, 25, .4), w.p(x - size/2 - .45, 34.5, 4.4), .9, .9, ASH, .1)
    s.box(f, (0, 0, 36.6), (78, 118, 4.4), ASH, 1.2)
    s.box(f, (0, 0, 39.6), (60, 98, 2.4), SOOT, .6)
    for y, r in ((-36, 11), (34, 7)):
        s.lathe(f.at(-14, y, 40), [(5, 0), (4, 5), (2, 6)], IRON, 12)
        s.dish(f.at(-14, y, 46).turn("y", 38), r, BONE, IRON)
    s.lathe(f.at(12, 6, 40), [(9, 0), (9, 4), (7.5, 5)], SOOT, 16)
    s.mast(f.at(12, 6, 44), 31, BRIGHT, RED)
    s.mast(f.at(20, -30, 40), 19, BRIGHT)
    for i in range(4):
        s.louvre(f.wall("+z", 40.8, -8 + 11*i, 20), 9, 14, BRIGHT, SOOT)
    for y in (-60, 60):
        s.box(f, (0, y, -2), (88, 6, 1.2), IRON, .3)
    return s


def yard_raft():
    """Stores hung below the dock: fuel, gas and plate in an open girder frame."""
    s, f = Solid(13), Frame()
    for x in (-103, -36, 36, 103):
        s.box(f, (x, 0, 0), (9, 812, 41), VOID, 1.)
        for side, name in ((-1, "-x"), (1, "+x")):
            if abs(x) == 103 and side*x > 0:
                continue
            s.box(f, (x + side*4.7, 0, 0), (.6, 806, 30), SOOT, .2)
        for z in (-19.4, 19.4):
            s.box(f, (x, 0, z), (13, 812, 3.6), IRON, .6)
    frames, pitch = 17, 812/17
    for side, name in ((-1, "-x"), (1, "+x")):
        w = f.wall(name, 107.4)
        s.clad(w, 806, 33, [SOOT, SLATE, SLATE, PRIMER], (22, 11), .6, dict(plate=8, split=3, louvre=2, service=4), (.3, .9))
        for i in range(frames + 1):
            y = max(-404, min(404, i*pitch - 406))
            s.box(f, (side*107.5, y, 0), (3, 6, 43), OCHRE if i % 4 == 0 else IRON, .5)
        s.pipes(w.at(0, -11, 1), 800, (1.4, .9), [BRASS, BRIGHT], IRON)
        s.lamps(w.at(0, 14.3, 1.1), 790, SODIUM, 24., (8, 1.1, .5))
    for i in range(frames + 1):
        y = max(-403, min(403, i*pitch - 406))
        for x, w in ((-69.5, 58), (0, 63), (69.5, 58)):
            s.truss(f.at(x, y, 0), w, 6, 38, 3, IRON, IRON, 2.6, "y")
    for i in range(frames):
        y = (i + .5)*pitch - 406
        for x, w in ((-69.5, 58), (0, 63), (69.5, 58)):
            load = s.rng.choices(("tanks", "sphere", "deck", "crates", "open"), (4, 2, 4, 3, 1))[0]
            g = f.at(x, y, 0)
            if load == "tanks":
                ink = s.rng.choice([BONE, ASH, OCHRE, SLATE])
                for k in (-1, 1):
                    s.tank(g.p(k*14.5, -21, -2), g.p(k*14.5, 21, -2), 12.5, shade(ink, s.rng.uniform(.8, 1.1)), IRON, 20)
                s.pipe([g.p(-14.5, 0, 11), g.p(-14.5, 0, 16), g.p(14.5, 0, 16), g.p(14.5, 0, 11)], .9, BRASS)
            elif load == "sphere":
                ink = s.rng.choice([BONE, ASH])
                ball = [(17*math.sin(math.pi*k/12), -17*math.cos(math.pi*k/12)) for k in range(13)]
                s.lathe(g, ball, ink, 24)
                s.loop(g, 16.6, 18.4, -1.2, 1.2, OCHRE, 24)
                for k in range(8):
                    a = math.tau*k/8
                    s.beam(g.p(17.6*math.cos(a), 17.6*math.sin(a), 0), g.p(22*math.cos(a), 21*math.sin(a), -18), 1.1, 1.1, IRON)
            elif load == "crates":
                s.box(g, (0, 0, -16), (w, pitch - 7, 1.4), (DECK, SOOT[1]), .2)
                s.crates(g.at(0, 0, -15.3), w - 8, pitch - 13, 26, [PRIMER, OCHRE, SLATE, BONE, ASH])
                s.box(g, (0, 0, -17.4), (3, pitch - 8, 1.6), IRON)
            elif load == "deck":
                s.box(g, (0, 0, 0), (w, pitch - 7, 34), VOID)
                for name in ("+z", "-z"):
                    s.clad(g.wall(name, 17), pitch - 8, w - 1, [SOOT, SLATE], (20, 15), .6)
        # Hangers up to the dock, inside the gap between the two hulls.
        if i % 2 == 0 and i not in (0, frames - 1):
            for x in (-58, 58):
                s.box(f, (x, y, 36.5), (7, 9, 31), SLATE, 1.)
                s.box(f, (x, y, 23.5), (13, 15, 4), IRON, .7)
                s.box(f, (x, y, 49.5), (13, 15, 4), IRON, .7)
            s.beam(f.p(-54, y, 24), f.p(54, y, 49), 2., 2., IRON)
            s.beam(f.p(-54, y, 49), f.p(54, y, 24), 2., 2., IRON)
    for side, name in ((-1, "-y"), (1, "+y")):
        w = f.wall(name, 405.5)
        s.box(w, (0, 0, -.5), (210, 36, 1), VOID)
        s.clad(w, 210, 36, YARD, (17, 12))
        for k in (-1, 1):
            s.box(w, (k*92, 0, 1.4), (8, 38, 2.6), STRIPE, .3, "-z")
    return s


def yard_crane():
    """One leg pair of a dockside crane. Its +X face looks into the basin."""
    s, f = Solid(14), Frame()
    for sx in (-1, 1):
        for sy in (-1, 1):
            # Bolted sections: grey below the quay, ochre above, one pale band for the crews to sight on.
            s.box(f, (sx*17.6, sy*15.2, -82), (8, 8, 106), SLATE, .9)
            for i in range(5):
                z, ink = -29 + (i + .5)*32.8, BONE if i == 3 else shade(OCHRE, s.rng.uniform(.8, 1.05))
                s.box(f, (sx*17.6, sy*15.2, z), (7.8, 7.8, 32.2), ink, .9)
                s.box(f, (sx*17.6, sy*15.2, z - 16.4), (9., 9., 2.2), SOOT, .4)
                s.box(f, (sx*21.6, sy*15.2, z), (.7, 4.4, 22), shade(ink, .72), .2)
                s.box(f, (sx*17.6, sy*19.2, z), (4.4, .7, 22), shade(ink, .72), .2)
            s.box(f, (sx*17.6, sy*15.2, -128), (9.6, 9.6, 12), STRIPE, .8)
            s.box(f, (sx*17.6, sy*15.2, 34), (9.4, 9.2, 5), IRON, .5)
    # Enclosed below the quay: winches, power and a lift.
    s.box(f, (0, 0, -68), (37, 32, 72), VOID, .8)
    for name, reach, width in (("+x", 18.5, 23), ("-x", 18.5, 23), ("+y", 16, 27), ("-y", 16, 27)):
        w = f.wall(name, reach)
        s.clad(w.at(0, -58), width, 50, YARD, (11, 9))
        s.radiator(w.at(0, -94), width, 20, BRASS)
    for i in range(8):  # K bracing on the open mast.
        z0, z1 = -30 + i*17.4, -30 + (i + 1)*17.4
        for side in (-1, 1):
            s.beam(f.p(side*17.6, -12, z0), f.p(side*17.6, 0, z1), 2.2, 2.2, IRON, .25)
            s.beam(f.p(side*17.6, 12, z0), f.p(side*17.6, 0, z1), 2.2, 2.2, IRON, .25)
            s.beam(f.p(-14, side*15.2, z0 if i % 2 else z1), f.p(14, side*15.2, z1 if i % 2 else z0), 2.2, 2.2, IRON, .25)
            s.box(f, (side*17.6, 0, z1), (3, 24, 3), OCHRE, .3)
            s.box(f, (0, side*15.2, z1), (28, 3, 3), OCHRE, .3)
            s.box(f, (side*19.4, 0, z1), (.7, 9, 6), OCHRE, .15)
    s.box(f, (-4, 0, 38), (12, 11, 142), SOOT, .5)
    s.clad(f.wall("+x", 2, 0, 38), 10, 138, [SLATE, SOOT], (10, 11), .4)
    s.lamps(f.wall("+y", 5.5, 4, 38).turn("z", 90), 130, SODIUM, 17., (3, .9, .4))
    for i, z in enumerate((-31, 21.4, 56.2, 91)):
        s.box(f, (0, 0, z), (46, 41, .9), IRON, .2)
        for name, reach, width in (("+x", 22.8, 40), ("-x", 22.8, 40), ("+y", 20.3, 45), ("-y", 20.3, 45)):
            s.railing(f.wall(name, reach, 0, z + .4), width, OCHRE, 5.)
    # Foot, and the ties that hold the mast off the dock wall.
    s.box(f, (0, 0, -120), (41, 36, 26), SOOT, 1.6)
    s.clad(f.wall("-x", 20.5, 0, -120), 34, 24, YARD, (11, 8))
    for z in (-62, -14, 26):
        for side in (-1, 1):
            s.truss(f.at(30, side*11, z), 20, 4.4, 9, 2, IRON, IRON, 1.6)
        s.box(f, (39, 0, z), (2.4, 34, 13), SLATE, .5)
    # Machinery house at the head.
    s.box(f, (0, 0, 121), (43, 38, 28), VOID, 1.2)
    for name, reach, width in (("+x", 21.4, 36), ("-x", 21.4, 36), ("+y", 18.9, 41), ("-y", 18.9, 41)):
        w = f.wall(name, reach)
        s.clad(w.at(0, 128), width, 12, [OCHRE], (12, 6))
        s.windows(w.at(0, 118), width - 3, 5.4, OFFICE, ASH, 8.)
        s.louvre(w.at(0, 111), width - 3, 6, BRIGHT, OCHRE, 1.2)
        s.lamps(w.at(0, 88 - 34, 1.5), width - 14, SODIUM, 8., (4, 1, .5))
    s.box(f, (0, 0, 135.6), (40, 35, 1.6), SOOT, .5)
    s.mast(f.at(-14, -11, 136), 15, BRIGHT, RED)
    s.lathe(f.at(-12, 10, 136), [(4, 0), (4, 3), (3, 4)], IRON, 12)
    return s


def yard_arm(load=False):
    """The boom. +X reaches over the basin, with the trolley and its fall below."""
    s, f = Solid(16 if load else 15), Frame()
    for side in (-1, 1):
        s.truss(f.at(0, side*17, 2), 72, 8, 21, 6, OCHRE, OCHRE, 2., "yz")
        s.box(f, (0, side*17, -11.4), (72, 3.4, 2.4), BRIGHT, .3)
        s.lamps(f.wall("+y" if side > 0 else "-y", 21.4, 0, 9.2), 60, SODIUM, 12., (5, 1., .5))
        s.walkway(f.wall("+y" if side > 0 else "-y", 20.8, 0, -6), 68, 3.4, IRON, OCHRE)
    for x in (-35, -18, 0, 18, 35):
        s.box(f, (x, 0, 12), (3.4, 38, 3), IRON, .4)
        s.box(f, (x, 0, -9), (3, 27, 2.4), IRON, .4)
    s.box(f, (-24, 0, 3), (22, 24, 20), VOID, .8)
    for name, reach, width in (("-x", 35, 24), ("+y", 12, 22), ("-y", 12, 22), ("+x", -13, 24)):
        along = {"+y": 24, "-y": -24}.get(name, 0)
        s.clad(f.wall(name, reach, along, 3), width, 19, [SLATE, SOOT], (11, 9))
    s.box(f, (-24, 0, 14), (24, 26, 2), OCHRE, .4)
    for x in (-3, 9):  # Hoist drums.
        s.tube(f.p(x, -12, 4), f.p(x, 12, 4), 4.2, IRON, 18)
        for y in (-12, -4, 4, 12):
            s.tube(f.p(x, y - .5, 4), f.p(x, y + .5, 4), 5.2, OCHRE, 18)
        s.tube(f.p(x, -3.4, 4), f.p(x, 3.4, 4), 4.6, BRASS, 18)
    trolley = 23
    s.box(f, (trolley, 0, -11), (14, 31, 5), OCHRE, .7)
    s.box(f, (trolley, 0, -7.6), (10, 22, 3), SOOT, .5)
    s.box(f, (trolley - 2, 21, -16), (9, 7, 8), ASH, .7)
    for name in ("+x", "+y", "-z"):
        s.windows(f.at(trolley - 2, 21, -16).wall(name, {"+x": 4.5, "+y": 3.5, "-z": 4}[name]), 6.4, 5.4, OFFICE, ASH)
    fall = -46 if load else -62
    for dx in (-3.4, 3.4):
        for dy in (-5, 5):
            s.box(f, (trolley + dx, dy, (fall - 13)/2), (.42, .42, -13 - fall), BRIGHT)
    s.box(f, (trolley, 0, fall - 2.4), (11, 15, 5), STRIPE, .8)
    for dy in (-5, 5):
        s.tube(f.p(trolley - 4.6, dy, fall - 2), f.p(trolley + 4.6, dy, fall - 2), 2.7, IRON, 14)
    s.pipe([f.p(trolley, 0, fall - 5), f.p(trolley, 0, fall - 9), f.p(trolley + 2.6, 0, fall - 12),
            f.p(trolley, 0, fall - 14.4), f.p(trolley - 2.8, 0, fall - 12)], .9, IRON)
    if load:  # A curved shell section on its way to the hull.
        g = f.at(trolley, 0, fall - 29)
        for dy in (-15, 15):
            s.beam(f.p(trolley, 0, fall - 12), g.p(0, dy, 7), .4, .4, BRIGHT)
        for k in range(6):
            a, b = (math.radians(38 + 17.4*(k + j)) for j in (0, 1))
            q = [(25*math.cos(t), 25*math.sin(t) - 18) for t in (a, b)]
            s.sheet([g.p(-17, *q[0]), g.p(17, *q[0]), g.p(17, *q[1]), g.p(-17, *q[1])], shade(PRIMER if k % 4 else ASH, .8 + .06*k))
        for x in (-17, -8.5, 0, 8.5, 17):
            for k in range(6):
                a, b = (math.radians(38 + 17.4*(k + j)) for j in (0, 1))
                s.beam(g.p(x, 24*math.cos(a), 24*math.sin(a) - 18), g.p(x, 24*math.cos(b), 24*math.sin(b) - 18), 1.4, 1., IRON, up=(1, 0, 0))
    return s


def yard_engine(torn=False):
    """A capital drive cut from its ship. The bell opens toward +X."""
    s = Solid(18 if torn else 17)
    f = Frame()
    g = Frame((0, 0, 0), (0, 1, 0), (0, 0, 1), (1, 0, 0))  # Turned about the thrust axis.
    # Thrust frame, sheared where the cutters went through.
    for i in range(8):
        a = math.tau*(i + .5)/8
        c, z = math.cos(a), math.sin(a)
        reach = -143 + s.rng.uniform(0, 9)
        s.beam(f.p(-112, 36*c, 36*z), f.p(reach, 41*c, 41*z), 5, 5, IRON, .5)
        s.beam(f.p(-112, 36*c, 36*z), f.p(reach + 9, 41*math.cos(a + .7), 41*math.sin(a + .7)), 2.6, 2.6, PRIMER)
    s.lathe(g, [(20, -119), (46, -119), (49.5, -115.5), (49.5, -107), (46, -104), (30, -104)], SLATE, 32, caps=False)
    s.lathe(g, [(0, -108), (20, -108)], VOID, 24, caps=False)
    s.lathe(g, [(20, -108), (20, -119)], VOID, 24, caps=False)
    s.loop(g, 19.4, 23.5, -122.4, -118.6, BRASS, 28, bevel=.7)
    s.loop(g, 40, 41.6, -120.6, -118.6, IRON, 32)
    for i in range(16):  # Stiffeners and access plates on the bulkhead.
        a = math.tau*i/16
        c, z = math.cos(a), math.sin(a)
        s.beam(f.p(-119.6, 23*c, 23*z), f.p(-119.6, 44.5*c, 44.5*z), 1.7, 3.2, SOOT, .25, up=(1, 0, 0))
        if s.rng.random() < .7:
            a += math.tau/32
            w = Frame(f.p(-119, 31.5*math.cos(a), 31.5*math.sin(a)), (0, -math.sin(a), math.cos(a)),
                      (0, -math.cos(a), -math.sin(a)), (-1, 0, 0))
            s.box(w, (0, 0, .7), (7.6, 13, 1.4), (SERVICE, shade(s.rng.choice([ASH, SOOT, PRIMER]), .8)[1]), .3, "-z")
    for i, (r, a) in enumerate(((0, 0), (12, .4), (12, 1.9), (11.5, 3.3), (12, 5.)) ):  # Feed lines, cut short.
        c, z = r*math.cos(a), r*math.sin(a)
        size = 5.4 if not i else 3.2
        end = -124 - s.rng.uniform(0, 9)
        s.tube(f.p(-108, c, z), f.p(end, c*1.04, z*1.04), size, BRASS if i % 2 else BRIGHT, 14, caps=False)
        s.tube(f.p(end + .4, c, z), f.p(end + .5, c, z), size*.96, VOID, 14)
        s.loop(Frame(f.p(-117, c, z), g.x, g.y, g.z), size*.9, size*1.35, -1, 1, IRON, 14)
    s.lathe(g, [(30, -104), (30, -60)], VOID, 24, caps=False)
    for i in range(6):  # Reaction tanks between the bulkheads.
        a = math.tau*i/6
        c, z = 36*math.cos(a), 36*math.sin(a)
        s.tank(f.p(-103, c, z), f.p(-61, c, z), 11, shade(BONE if i % 3 else OCHRE, .8), BRASS, 18)
        a += .52
        c, z = 40*math.cos(a), 40*math.sin(a)
        s.pipe([f.p(-104, c*.8, z*.8), f.p(-98, c, z), f.p(-64, c, z), f.p(-58, c*.9, z*.9)], 2., BRASS)
    s.lathe(g, [(30, -61), (47, -61), (50.5, -58), (50.5, -51), (48, -49), (42, -49)], OCHRE, 32, caps=False)
    s.loop(g, 50.3, 50.9, -57, -52, STRIPE, 32)
    # Field coils, seen wherever a cowl panel is missing.
    s.lathe(g, [(42, -49), (42, 50)], VOID, 32, caps=False)
    for i in range(10):
        x = -44 + i*10
        s.loop(g, 41.5, 46.2, x - 2.7, x + 2.7, BRASS, 32, bevel=1.)
        s.loop(g, 41.5, 44, x + 3.6, x + 5.4, IRON, 32)
    for ring in range(4):
        for i in range(10):
            if s.rng.random() < (.52 if torn else .16):
                continue
            x, a = -48 + ring*24.6, 36*i
            ink = shade(s.rng.choices([SLATE, ASH, SOOT], (5, 3, 1))[0], s.rng.uniform(.8, 1.1))
            s.loop(g, 47.2, 49.4, x + .4, x + 24., ink, 5, (a + .8, a + 35.2), .4)
            if s.rng.random() < .4:
                w = Frame(g.p(0, 0, x + 12), g.d(-math.sin(math.radians(a + 18)), math.cos(math.radians(a + 18)), 0), g.z,
                          g.d(math.cos(math.radians(a + 18)), math.sin(math.radians(a + 18)), 0)).at(0, 0, 48.6)
                s.louvre(w, 14, 14, BRIGHT, SOOT, 1.7)
    for x in (-24.2, .4, 25):
        s.loop(g, 47.5, 50.6, x - .9, x + .9, IRON, 32, bevel=.4)
    s.lathe(g, [(42, 49), (48, 49), (50.5, 51), (50.5, 57), (47, 60), (25.5, 62)], SLATE, 32, caps=False)
    # Bell: hoops outside, vanes and a soot-black throat inside.
    bell = [(26 + 22.5*math.sin(math.pi/2*k/9)**1.15, 61 + 83*k/9) for k in range(10)]
    s.lathe(g, bell, (SCORCH, paint("8a857e")), 40, caps=False)
    s.lathe(g, [(r - 1.8, z) for r, z in reversed(bell)], (SCORCH, paint("3a3532")), 40, caps=False)
    s.lathe(g, [(bell[-1][0], 144), (bell[-1][0] - 1.8, 144)], BRIGHT, 40, caps=False)
    for r, z in bell[1:]:
        s.loop(g, r - .6, r + 1.5, z - 1.1, z + .7, IRON, 40)
    s.lathe(g, [(24.5, 66), (0, 66)], VOID, 24, caps=False)
    for i in range(12):
        a = math.tau*i/12
        s.beam(g.p(4*math.cos(a), 4*math.sin(a), 68), g.p(24*math.cos(a), 24*math.sin(a), 70), 1., 5., IRON, up=(1, 0, 0))
    s.lathe(g, [(6, 66), (6, 74), (0, 84)], IRON, 16)
    for i in range(6):  # Gimbal rams and feed lines.
        a = math.tau*(i + .5)/6
        c, z = math.cos(a), math.sin(a)
        s.tube(f.p(55, 46*c, 46*z), f.p(80, 44*c, 44*z), 2.6, OCHRE, 10)
        s.tube(f.p(80, 44*c, 44*z), f.p(101, 46*c, 46*z), 1.5, BRIGHT, 10)
        a += .3
        c, z = math.cos(a), math.sin(a)
        s.pipe([f.p(56, 40*c, 40*z), f.p(66, 40*c, 40*z), f.p(72, 32*c, 32*z)], 1.8, BRASS)
    return s


# Kepler Excavation

def mine_trestle():
    """The ore conveyor between the two mills, in a trussed gallery."""
    s, f = Solid(41), Frame()
    g = Frame((0, 0, 0), (0, 1, 0), (-1, 0, 0), (0, 0, 1))
    s.truss(g, 490, 62, 54, 14, BONE, OCHRE, 4.6, "yz", .7)
    s.box(g, (0, 0, 1), (488, 42, 34), VOID, 1.)
    bays, pitch = 14, 35.
    for i in range(bays):
        x = (i + .5)*pitch - 245
        for side, name in ((-1, "-y"), (1, "+y")):
            w = g.wall(name, 21, -side*x, 1)
            if i % 4 == 1:
                s.windows(w.at(0, 6), pitch - 3, 9, OFFICE, ASH)
                s.clad(w.at(0, -8), pitch - 2, 15, [ASH, SLATE], (11, 7.5))
            elif i % 4 == 3:
                s.louvre(w, pitch - 4, 26, BRIGHT, SLATE, 2.)
            else:
                s.clad(w, pitch - 2, 32, [ASH, BONE, SLATE, OCHRE], (11, 8))
        # Ore rides the open belt in heaped trays.
        s.box(g, (x, 0, 19), (pitch - 1.6, 26, 3), (DECK, SOOT[1]), .4)
        for k in (-1, 1):
            s.box(g, (x, k*14, 21), (pitch - 1.6, 2, 6), IRON, .3)
            s.lamps(g.at(x, k*28.6, 24.6).wall("+z", 2.6).turn("z", 90), pitch*.62, SODIUM, 9., (6, 1.2, .5))
        for k in range(3):
            r = s.rng.uniform(4, 7.6)
            s.lathe(g.at(x + (k - 1)*10, s.rng.uniform(-4, 4), 20).turn("z", s.rng.uniform(0, 90)),
                    [(r, 0), (r*.86, r*.4), (r*.4, r*.75), (0, r*.8)], (SCORCH, paint("5a4632")), 7, caps=False)
        s.clad(g.at(x).wall("-z", 16).turn("z", 90), pitch - 2, 40, [SLATE, SOOT], (16, 13))
        if i % 2:
            s.box(g, (x + pitch/2, 0, 0), (5, 60, 52), VOID, .6)
            for k in (-1, 1):
                s.box(g, (x + pitch/2, k*29.4, 0), (7, 3.4, 55), IRON, .5)
    for side, name in ((-1, "-y"), (1, "+y")):
        s.pipes(g.wall(name, 21.6, 0, -14), 486, (1.6, 1.1), [BRASS, BRIGHT], IRON)
        s.walkway(g.wall(name, 21.6, 0, -9), 486, 6., IRON, OCHRE)
    return s


# The Orchard

def ark_keel():
    """A main hull. +Z faces away from the rescue lane, -Z lights it."""
    s, f = Solid(21), Frame()
    core = [(66, -53), (79, -43), (79, 32), (57, 50), (-57, 50), (-79, 32), (-79, -43), (-66, -53)]
    s.prism(f, core, 1046, (DARK, paint("10181b")))
    bays, pitch = 10, 104.6
    for i in range(bays + 1):
        x = i*pitch - 523
        rim = [(68, -57), (83, -45), (83, 34), (60, 54), (-60, 54), (-83, 34), (-83, -45), (-68, -57)]
        s.prism(f.at(x), rim, 7, UMBER)
        s.prism(f.at(x), [(y*1.003, z*1.005) for y, z in rim], 2.6, BRASS)
        for side in (-1, 1):
            s.box(f, (x, side*83, -6), (12, 3, 26), IVORY, .8)
            s.box(f, (x, side*84.6, -6), (5, 1, 14), BRASS, .3)
    for i in range(bays):
        x = (i + .5)*pitch - 523
        size = pitch - 9
        for side, name in ((-1, "-y"), (1, "+y")):
            w = f.wall(name, 79)
            along = -side*x
            job = "abacdbacab"[(i*3 + (side > 0)*4) % 10]
            if job == "a":  # Cabin decks.
                for row in range(5):
                    s.windows(w.at(along, 25 - 12.2*row), size - 2, 8., CABIN, IVORY, 9.)
                s.clad(w.at(along, -38), size, 9, ARK, (14, 9))
            elif job == "b":  # A planted gallery, three decks high.
                s.windows(w.at(along, 5), size - 2, 38, GROVE, IVORY, 12.)
                for k in range(9):
                    s.box(w, (along + (k - 4)*size/9, 5, 1.6), (1.4, 38, 2.), BRASS, .3, "-z")
                s.lamps(w.at(along, 26.5, .8), size - 8, GROW, 12., (7, 1.1, .5))
                s.clad(w.at(along, -28.5), size, 28, ARK, (14, 9))
            elif job == "c":  # Stores: doors and conduit.
                for k in (-1, 1):
                    s.door(w.at(along + k*24, -8), 34, 42, TIN, IVORY, GROW)
                s.clad(w.at(along, 23), size, 17, ARK, (14, 8))
                s.clad(w.at(along, -36.5), size, 12, ARK, (14, 12))
            else:
                s.radiator(w.at(along, 4), size - 2, 42, BRASS, (RADIATOR, paint("8d9a98")))
                s.clad(w.at(along, -30), size, 24, ARK, (14, 8))
            # Upper chamfer: 28 m of sloping plate between the frames.
            g = Frame(f.p(x, side*68, 41), (-side, 0, 0), unit((0, -side*22, 18)), unit((0, side*18, 22)))
            if i % 3 == 1:
                s.windows(g, size - 2, 24, GROVE, IVORY, 12.)
            else:
                s.clad(g, size, 27, ARK, (17, 9), mix=dict(plate=9, split=3, louvre=1, service=1))
            g = Frame(f.p(x, side*72.5, -48), (side, 0, 0), unit((0, side*13, 10)), unit((0, side*10, -13)))
            s.clad(g, size, 15, [TIN, PINE], (15, 15))
        top = f.wall("+z", 50).turn("z", 90)
        for side in (-1, 1):
            s.clad(top.at(x, side*36), size, 38, ARK, (17, 12), mix=dict(plate=9, split=3, louvre=1, service=2))
        # Dorsal trunk with its valves and access houses.
        s.box(f, (x, 0, 53), (size, 26, 7), PINE, 1.)
        for k in (-1, 0, 1):
            s.tube(f.p(x - size/2, k*7.4, 57), f.p(x + size/2, k*7.4, 57), 2.5, [BRASS, IVORY, TIN][k], 12)
        s.box(f, (x + 8, 0, 57.4), (10, 27, 6), IVORY, 1.)
        s.box(f, (x - 24, 28, 53), (18, 12, 6), CREAM, .8)
        s.windows(f.at(x - 24, 34, 53.4).wall("+y", 0), 15, 3.4, CABIN, IVORY)
        # Facing the lane: guide lights either side of a service trench.
        under = f.wall("-z", 53).turn("z", 90)
        s.clad(under.at(x, 0), size, 40, [PINE, TIN], (17, 10), mix=dict(plate=5, service=5, louvre=2, bare=2))
        for side in (-1, 1):
            s.clad(under.at(x, side*43), size, 42, [CREAM, TIN, IVORY], (17, 13), mix=dict(plate=9, split=3, service=1))
            s.lamps(under.at(x, side*21.4, 1.), size, CYAN, 12.5, (8.5, 1.5, .5))
    for side, name in ((-1, "-x"), (1, "+x")):
        w = f.wall(name, 526)
        s.box(w, (0, -2, 1.2), (150, 88, 2.4), UMBER, 1., "-z")
        s.door(w.at(0, -14, 2.4), 62, 50, TIN, IVORY, GROW)
        for k in (-1, 1):
            for row in range(5):
                s.windows(w.at(k*54, 22 - 12*row, 2.4), 40, 8, CABIN, IVORY, 8.)
            s.box(w, (k*33, -10, 3.4), (3, 70, 3), BRASS, .6, "-z")
        s.windows(w.at(0, 26, 2.4), 60, 20, GROVE, IVORY, 10.)
        s.box(w, (0, 42, 4), (130, 5, 5), IVORY, 1., "-z")
        s.lamps(w.at(0, 42, 6.5), 120, CYAN, 15., (9, 1.5, .5))
    return s


def ark_rail():
    """A side keel, walked daily. Rings clamp it at the ends and the middle."""
    s, f = Solid(22), Frame()
    s.prism(f, octagon(33, 33, 9), 846, (DARK, paint("10181b")))
    ribs = 34
    for i in range(ribs + 1):
        x = (i/ribs - .5)*842
        big = i % 4 == 0
        s.prism(f.at(x), octagon(42 if big else 38, 42 if big else 38, 11), 5 if big else 2.4, IVORY if big else BRASS)
        if big:
            s.prism(f.at(x), octagon(42.6, 42.6, 11.2), 1.5, BRASS)
    for i in range(ribs):
        x, size = ((i + .5)/ribs - .5)*842, 842/ribs - 4.4
        for k, name in enumerate(("+y", "+z", "-y", "-z")):
            w = f.at(x).wall(name, 16.5)
            if name in ("+z", "-z"):
                w = w.turn("z", 90)
            if (i + k) % 3 == 0:
                s.windows(w, size, 9, CABIN if k % 2 else GROVE, IVORY, 9.)
            else:
                s.clad(w, size, 14, ARK, (11, 7), .4)
        for k in range(4):
            t = math.radians(45 + 90*k)
            g = Frame(f.p(x, 17*math.cos(t), 17*math.sin(t)), (1, 0, 0), (0, -math.sin(t), math.cos(t)), (0, math.cos(t), math.sin(t)))
            s.box(g, (0, 0, .4), (size, 10, 1.), shade([CREAM, TIN][k % 2], s.rng.uniform(.85, 1.05)), .3, "-z")
            s.tube(g.p(-size/2, 0, 2.2), g.p(size/2, 0, 2.2), 1.2, [BRASS, IRON][k % 2], 8, caps=False)
    return s


def ark_crown():
    """The arboretum: a glass vault the length of a street, on the bridge decks."""
    s, f = Solid(23), Frame()
    s.box(f, (0, 0, -31), (333, 132, 45), (DARK, paint("10181b")), 1.5)
    for side, name in ((-1, "-y"), (1, "+y")):
        w = f.wall(name, 66)
        for row in range(2):
            s.windows(w.at(0, -19 - 11*row), 326, 7.6, CABIN, IVORY, 9.)
        s.clad(w.at(0, -45), 332, 16, ARK, (18, 8))
        s.box(w, (0, -10, 1.5), (338, 5, 5), IVORY, 1., "-z")
        s.lamps(w.at(0, -10, 4), 320, CYAN, 16., (9, 1.3, .5))
        for i in range(10):
            s.box(w, ((i - 4.5)*36, -32, 1.6), (5, 42, 3.4), BRASS if i % 3 == 0 else UMBER, .6, "-z")
    # Ribs and panes follow a flattened arch.
    arch, ribs = [], 17
    for k in range(13):
        t = math.pi*k/12
        arch.append((66*math.copysign(abs(math.cos(t))**.72, math.cos(t)), -9 + 59*math.sin(t)**.72))
    for i in range(ribs + 1):
        x = (i/ribs - .5)*326
        for a, b in zip(arch, arch[1:]):
            s.beam(f.p(x, *a), f.p(x, *b), 3.4 if i % 4 == 0 else 1.8, 3.4 if i % 4 == 0 else 2., IVORY if i % 4 == 0 else BRASS, .3,
                   up=(1, 0, 0), over=.7)
    for k, (a, b) in enumerate(zip(arch, arch[1:])):
        s.quad([f.p(-163, *a), f.p(163, *a), f.p(163, *b), f.p(-163, *b)], GROVE, flip=True)
        s.beam(f.p(-163, *a), f.p(163, *a), .8, 1.4, IVORY)
    s.box(f, (0, 0, 51), (328, 18, 5), IVORY, 1.2)
    for i in range(8):
        s.louvre(f.at((i - 3.5)*40).wall("+z", 53.4).turn("z", 90), 26, 11, BRIGHT, CREAM)
    s.lamps(f.wall("+y", 9, 0, 51), 300, GROW, 20., (8, 1., .5))
    s.lamps(f.wall("-y", 9, 0, 51), 300, GROW, 20., (8, 1., .5))
    for side, name in ((-1, "-x"), (1, "+x")):
        w = f.wall(name, 163.5)
        face = [w.p(y, z, 0) for y, z in (arch if side > 0 else [(-y, z) for y, z in arch])]
        s.face(face, [w.z], [(p[1], p[2]) for p in face], GROVE)
        for k in range(7):
            t = math.pi*(k + .5)/7
            s.beam(w.p(0, -9, .6), w.p(63*math.cos(t), -9 + 54*math.sin(t)**.72, .6), 1.6, 1.6, IVORY)
        s.loop(Frame(w.p(0, -9, 0), w.x, w.y, w.z), 15, 19, -.5, 3, BRASS, 28)
        w = f.wall(name, 166.5)
        s.windows(w.at(0, -18), 126, 10, CABIN, IVORY, 10.)
        s.door(w.at(0, -39), 40, 28, TIN, IVORY, GROW)
        for k in (-1, 1):
            s.clad(w.at(k*43, -39), 44, 28, ARK, (14, 9))
        s.box(w, (0, -10, 2), (136, 5, 5), IVORY, 1., "-z")
    s.mast(f.at(-120, 0, 53), 40, BRIGHT, RED)
    s.mast(f.at(132, 5, 53), 26, BRIGHT)
    s.dish(f.at(112, 0, 58).turn("y", -30), 9, IVORY, IRON)
    s.tube(f.p(112, 0, 52), f.p(112, 0, 58), 2, IRON)
    return s


SLOTS = [-188 + 82*k for k in range(7)]


def ark_branch():
    """A gantry. Seven boat stations hang along it, counted outward from the hull (-Y)."""
    s, f = Solid(24), Frame()
    g = Frame((0, 0, 0), (0, 1, 0), (-1, 0, 0), (0, 0, 1))  # X runs out along the branch.
    s.truss(g, 758, 94, 54, 19, IVORY, BRASS, 4.2, "yz", .7)
    s.prism(g, octagon(46, 36, 11), 744, (DARK, paint("10181b")))
    bays, pitch = 18, 744/18
    for i in range(bays):
        x, size = (i + .5)*pitch - 372, pitch - 3.4
        for side, name in ((-1, "-y"), (1, "+y")):
            w = g.wall(name, 23, -side*x)
            if i % 3 == 1:
                s.windows(w, size, 13, GROVE, CREAM, 10.)
            elif i % 3 == 2:
                s.windows(w, size, 7, CABIN, CREAM, 8.)
            else:
                s.clad(w, size, 14, [CREAM, TIN], (12, 7), .4)
        s.clad(g.at(x).wall("+z", 18).turn("z", 90), size, 24, [CREAM, TIN, IVORY], (14, 8), .5)
        s.prism(g.at(x - pitch/2), octagon(48.5, 38.5, 11.5), 2.6, BRASS)
        # Grow lamps under the branch, between the boats.
        for k in (-1, 1):
            s.box(g, (x, k*14, -19), (size - 6, 8, 2.4), PINE, .5)
            s.lamps(g.at(x, k*14).wall("-z", 20.2).turn("z", 90), size - 8, GROW, 9., (6.4, 2.2, .5))
    for side in (-1, 1):
        s.lamps(g.wall("+y" if side > 0 else "-y", 47.2, 0, 23), 740, CYAN, 20.5, (10, 1.3, .6))
        s.pipes(g.wall("+y" if side > 0 else "-y", 30, 0, -14), 740, (2., 1.3), [BRASS, TIN])
        s.railing(g.at(0, side*45, 27.2).turn("x", 90), 740, BRASS, 13.)
        s.box(g, (0, side*36, 26.4), (744, 15, .8), (DECK, TIN[1]), .15)
    for x in SLOTS:
        s.box(g, (x, 0, 22), (34, 92, 11), IVORY, 1.6)
        s.box(g, (x, 0, 28), (20, 40, 3), PINE, .8)
        for side in (-1, 1):
            s.box(g, (x, side*45, 0), (26, 7, 54), CREAM, 1.2)
            s.box(g, (x, side*48.6, 4), (12, 1.6, 30), BRASS, .4)
            s.box(g, (x, side*49.5, 12), (6, 1, 3), GROW)
            s.tube(g.p(x - 11, side*15, -22), g.p(x + 11, side*15, -22), 5, IRON, 16)
            for dx in (-10, 0, 10):
                s.tube(g.p(x + dx - .6, side*15, -22), g.p(x + dx + .6, side*15, -22), 6.2, BRASS, 16)
        # The docking cup over each boat's collar.
        s.lathe(g.at(x, 0, 0), [(13, -28), (17, -28), (19, -25), (19, -20), (15, -17)], IVORY, 24, caps=False)
        s.lathe(g.at(x, 0, 0), [(13, -17), (13, -28)], VOID, 24, caps=False)
        s.loop(g.at(x, 0, 0), 16.4, 17.8, -28.6, -27.8, CYAN, 24)
    for side, name in ((-1, "-x"), (1, "+x")):
        w = g.wall(name, 372)
        s.door(w, 24, 24, TIN, IVORY, GROW)
    s.box(g, (377, 0, 24), (5, 60, 5), IVORY, .8)
    s.mast(g.at(374, 38, 27), 24, BRIGHT, RED)
    return s


def ark_boat(spare=False):
    """A lifeboat, hung nose up from its collar."""
    s, f = Solid(26 if spare else 25), Frame()
    band = MOSS if spare else FLARE
    s.lathe(f, [(0, -86), (14, -84.6), (22, -80.5), (26, -74), (26, -71)], (SCORCH, paint("4a4038")), 36, caps=False)
    s.lathe(f, [(26, -71), (28.2, -69.5), (28.2, -64), (26.4, -62.5)], BRASS, 36, caps=False)
    s.lathe(f, [(25.6, -62.5), (25.6, 50)], (DARK, paint("141c1f")), 36, caps=False)
    rows = [(-62, -44, IVORY), (-43, -25, band), (-24, -6, IVORY), (-5, 13, IVORY), (27, 46, IVORY)]
    for z0, z1, ink in rows:
        for i in range(9):
            tone = shade(ink, s.rng.uniform(.86, 1.06))
            if s.rng.random() < .13:
                tone = shade(DRAB, .9)
            s.loop(f, 26, 27.4, z0, z1, tone, 4, (40*i + 1, 40*i + 39), .3)
    s.lathe(f, [(26.4, 14), (26.4, 26)], CABIN, 36, caps=False)
    for z in (13.8, 26.2):
        s.loop(f, 25.8, 28, z - .7, z + .7, CREAM, 36, bevel=.3)
    for i in range(12):
        s.box(f.turn("z", 30*i), (26.8, 0, 20), (1.6, 1.4, 12), CREAM, .2)
    s.loop(f, 26, 28.6, 46.8, 51.6, BRASS, 36, bevel=.8)
    s.loop(f, 27.6, 28.9, 31.4, 33.2, CYAN, 36)
    s.lathe(f, [(26, 51.6), (24, 60), (18.6, 70), (15, 74)], shade(IVORY, .95), 36, caps=False)
    for i in range(6):
        t = f.turn("z", 60*i + 14)
        s.beam(t.p(26.4, 0, 52), t.p(16, 0, 74), 1.4, 1.4, band)
        s.box(t, (22.2, 9, 63), (4, 5, 4), CABIN if i % 2 else VOID, .4)
    s.lathe(f, [(15, 74), (16, 75), (16, 79), (12.4, 81), (12.4, 87), (10, 87), (10, 82), (0, 82)], TIN, 28, caps=False)
    s.loop(f, 12.2, 13.4, 83, 84.4, BRASS, 28)
    # Engines, skids folded along the hull, and a hatch.
    for i in range(4):
        t = f.turn("z", 90*i + 45)
        s.box(t, (27, 0, -46), (6, 11, 30), CREAM, 1.2)
        s.box(t, (27, 0, 0), (3.4, 5, 62), TIN, .7)
        s.box(t, (28, 0, 28), (3, 8, 8), IRON, .6)
        s.lathe(t.at(24.6, 0, 0), [(2.4, -62), (4.4, -72), (4.4, -73), (3.7, -73), (1.6, -64), (0, -64)][::-1], (SCORCH, paint("6d645c")), 14, caps=False)
        t = f.turn("z", 90*i)
        if i % 2 == 0:
            s.box(t, (27.3, 0, -14), (1.6, 13, 17), CREAM, .5)
            s.box(t, (28.2, 0, -14), (.6, 9, 13), band, .2)
            s.box(t, (28.6, 0, -9.6), (.4, 5, 2.4), CABIN)
        else:
            s.radiator(t.wall("+x", 26.8, 0, -15), 15, 30, BRASS, (RADIATOR, paint("7c8a88")))
    return s


def ark_arc(radius, dock=False):
    """A sixteenth of a load ring. Z points out from the bore."""
    s, f = Solid(int(radius) + dock), Frame()
    g = Frame((0, 0, -radius), (0, 0, 1), (0, 1, 0), (-1, 0, 0))  # Radius, tangent, axis.
    lo, hi = -11.25, 11.25
    s.loop(g, radius - 25, radius + 23, -31, 31, (DARK, paint("121a1d")), 6, (lo + .3, hi - .3), 2.)
    # Joint collars, ivory over copper.
    for a in (lo, hi):
        near, far = (a, a + 2.1) if a < 0 else (a - 2.1, a)
        s.loop(g, radius - 31, radius + 31, -36.4, 36.4, IVORY, 2, (near, far), 2.4)
        inner = (far, far + .5) if a < 0 else (near - .5, near)
        s.loop(g, radius - 29, radius + 29, -34, 34, BRASS, 1, inner, 1.)
    span = (lo + 2.7, hi - 2.7)
    step = (span[1] - span[0])/6
    for i in range(6):  # Winding packs around the box section.
        a = span[0] + i*step
        s.loop(g, radius - 27.4, radius + 25.4, -33, 33, BRASS if i % 2 else (STEEL, paint("5d666a")), 1, (a + .28, a + step*.62), 1.6)
    for side in (-1, 1):  # Side plates over the packs, with a hatch or a port.
        for i in range(3):
            a0, a1 = span[0] + (span[1] - span[0])*i/3 + .12, span[0] + (span[1] - span[0])*(i + 1)/3 - .12
            z = (33.4, 35.2) if side > 0 else (-35.2, -33.4)
            if i == 1:
                s.loop(g, radius - 24, radius - 13, *z, DRAB, 2, (a0, a1), .4)
                s.loop(g, radius + 11, radius + 21, *z, CREAM, 2, (a0, a1), .4)
                w = Frame(g.p(radius - 1, 0, side*34), (0, side, 0), (0, 0, 1), (-side, 0, 0))
                if dock:
                    s.loop(w, 9.4, 12.4, -1, 3.4, IVORY, 24, bevel=.8)
                    s.loop(w, 8.6, 9.6, 0, 2.4, CYAN, 24)
                    s.disc(w.at(0, 0, .4), 9.4, (PLATE, PINE[1]), 1, 24)
                    s.box(w, (0, 0, 1.), (1, 17, 1.4), BRASS)
                else:
                    s.windows(w.at(0, 0, 0), 23, 9, CABIN, IVORY, 7.)
                    s.louvre(w.at(0, -8.4), 22, 5, BRIGHT, CREAM, 1.2)
                    s.louvre(w.at(0, 8.4), 22, 5, BRIGHT, CREAM, 1.2)
            else:
                s.loop(g, radius - 24, radius - 1, *z, IVORY if i else CREAM, 2, (a0, a1), .4)
                s.loop(g, radius + .8, radius + 21, *z, CREAM if i else IVORY, 2, (a0, a1), .4)
    # Lining: continuous guide light in the bore, between scuffed bumpers.
    s.loop(g, radius - 31, radius - 27, -20, -8, PINE, 6, span, .6)
    s.loop(g, radius - 31, radius - 27, 8, 20, PINE, 6, span, .6)
    s.loop(g, radius - 30.4, radius - 29, -4.6, 4.6, CYAN, 6, (lo, hi))
    for side in (-1, 1):
        s.loop(g, radius - 31.6, radius - 28, side*6.5 - 1, side*6.5 + 1, IVORY, 6, (lo, hi), .4)
    # Outside: cooling fins and the bus.
    for i in range(7):
        t = math.radians(span[0] + (span[1] - span[0])*(i + .5)/7)
        w = Frame(g.p((radius + 25)*math.cos(t), (radius + 25)*math.sin(t), 0), (-1, 0, 0),
                  g.d(-math.sin(t), math.cos(t), 0), g.d(math.cos(t), math.sin(t), 0))
        if dock and 1 < i < 5:
            if i == 3:
                s.box(w, (0, 0, 3), (46, 38, 6), CREAM, 1.)
                s.windows(w.at(0, 0, 0).wall("+x", 23, 0, 3), 32, 4, CABIN, IVORY)
                s.windows(w.at(0, 0, 0).wall("-x", 23, 0, 3), 32, 4, CABIN, IVORY)
                s.box(w, (0, 0, 7), (20, 16, 3), TIN, .7)
        else:
            s.box(w, (0, 0, 2.5), (54, 2., 6), (RADIATOR, paint("7c8a88")), .3)
    s.loop(g, radius + 25, radius + 28.4, -31, -27.6, BRASS, 6, span)
    s.loop(g, radius + 25, radius + 28.4, 27.6, 31, TIN, 6, span)
    return s


# Meridian Relay

def reed(size, seed, snapped=False):
    """A resonator: two glazed blades, node to tip, tuned like a fork."""
    s, f = Solid(seed), Frame()
    wx, wy, h = size
    half, r = h/2, min(wx, wy)/2
    small = h < 120
    course = max(4, round(half/(8 if small else 24)))
    collar = max(half*.075, r*.45)
    broken = s.rng.randrange(2) if snapped else None
    for end in (-1, 1):
        g = f if end > 0 else f.turn("x", 180)
        for blade, side in enumerate((-1, 1)):
            stop = .42 if snapped and end > 0 and blade == broken else 1.
            for i in range(course):
                a, b = collar + (half - collar)*i/course, collar + (half - collar)*(i + 1)/course
                if (i + 1)/course > stop:
                    break
                k0, k1 = (1. - .62*(v/half)**1.6 for v in (a, b))
                last = (i + 2)/course > stop and stop < 1
                ink = shade(GLAZE, s.rng.uniform(.78, 1.12))
                gap = (b - a)*.035
                sections = []
                for z, k in ((a + gap, k0), (b - gap, k1)):
                    # An outer convex face and a flat inner one, either side of the slot.
                    x0, x1, y = side*wx*.09, side*wx*.5*(.35 + .65*k), wy*.44*k
                    sections.append([(x0, -y), (side*wx*.27*(.5 + .5*k), -y*1.08), (x1, -y*.42), (x1, y*.42),
                                     (side*wx*.27*(.5 + .5*k), y*1.08), (x0, y)])
                low, high = ([g.p(x, y, z) for x, y in sec] for sec, z in zip(sections, (a + gap, b - gap)))
                if last:
                    high = [add(p, g.z, s.rng.uniform(-.55, .7)*(b - a)) for p in high]
                for q in range(6):
                    n = (q + 1) % 6
                    s.quad([low[q], low[n], high[n], high[q]], ink, flip=side < 0)
                    m = [tuple((c[j]*.985 + o[j]*.015) for j in range(3)) for c, o in ((low[q], high[q]), (low[n], high[n]))]
                    s.quad([low[q], low[n], m[1], m[0]], PALE, 1., flip=side < 0)
                if not small:  # A service spine up the outer edge, with a landing at each course.
                    foot, head = (add(ring[2], ring[3]) for ring in (low, high))
                    s.beam([v/2 for v in foot], [v/2 for v in head], wy*.13*k1, wx*.05, BASALT, .3, up=g.x, over=gap)
                    s.box(g, (sections[0][2][0], 0, a), (wx*.10, wy*.24*k0, 1.6), IRON, .2)
                    if i % 2:
                        s.box(g, (sections[0][2][0] + side*wx*.05, 0, a), (.6, wy*.12*k0, .9), NODE)
                for ring, up in ((low, -1), (high, 1)):
                    s.face(ring, [g.d(0, 0, up)], [(p[0], p[1]) for p in ring], PALE)
                # A steel tie across the slot and a lit conductor inside it.
                s.box(g, (0, 0, a), (wx*.55*k0, wy*.34*k0, max(.8, gap*2.2)), IRON, .2)
                if i % 3 == 0 and not small:
                    kx, ky = wx*(.36 + .62*k0), wy*(.3 + .7*k0)
                    s.prism(g.at(0, 0, a).turn("y", -90), octagon(ky, kx, min(kx, ky)*.24), 1.2, BASALT)
            if stop == 1.:
                z = half
                s.box(g, (side*wx*.15, 0, z - collar*.12), (wx*.13, wy*.28, collar*.3), BRASS, .4)
            else:  # Lattice left standing where the blade sheared.
                s.truss(Frame(g.p(side*wx*.2, 0, half*(.42 + .17)), g.z, g.y, tuple(-c for c in g.x)), half*.4, wx*.2, wy*.26, 6, IRON, BRASS, max(.6, r*.05), "yz", 0.)
        s.box(g, (0, 0, half*.5), (wx*.035, wy*.12, half*.9), shade(NODE, .55))
    # The socket: a split clamp, cooling collars and two lit rings.
    s.prism(Frame((0, 0, 0), (0, 0, 1), (0, 1, 0), (-1, 0, 0)), octagon(wy*.94, wx*.94, r*.42), collar*2, BASALT)
    for z in (-1, 1):
        g = Frame((0, 0, z*collar*.55), (0, 0, 1), (0, 1, 0), (-1, 0, 0))
        s.prism(g, octagon(wy*1.0, wx*1.0, r*.45), collar*.42, SLATE)
        s.prism(g.at(z*collar*.32), octagon(wy*.97, wx*.97, r*.44), collar*.12, NODE)
        s.prism(g.at(z*collar*.62), octagon(wy*.86, wx*.86, r*.4), collar*.3, BRASS)
    if not small:
        for name, reach, w in (("+x", wx*.47, wy), ("-x", wx*.47, wy), ("+y", wy*.47, wx), ("-y", wy*.47, wx)):
            s.windows(f.wall(name, reach, 0, 0), w*.5, collar*.5, (GLASS, paint("bfe9ff")), ASH, 7.)
            s.railing(f.wall(name, reach + 1, 0, collar + .5), w*.7, BRIGHT, 6.)
    return s


def beacon_arm():
    """Carries a relay's warning lamp clear of the blades. The lamp hangs at +X."""
    s, f = Solid(40), Frame()
    s.truss(f.at(-22.5), 40, 5, 6, 5, IRON, IRON, 1.1)
    s.box(f, (-43, 0, 0), (4, 14, 17), BASALT, .8)
    s.box(f, (-3.4, 0, 0), (4, 8, 9), OCHRE, .7)
    s.lathe(Frame((0, 0, 0), (0, 1, 0), (0, 0, 1), (1, 0, 0)), [(3.4, -2), (3.4, .4), (2.6, 1.2)], IRON, 14)
    s.beam(f.p(-42, 0, -7.5), f.p(-12, 0, -2.6), 1., 1., IRON)
    return s


# Survey sites. Each mesh covers every collider at its site, centred on the main one.

def site_drill():
    """Shift Six's drill, still seated in the claim."""
    s, f = Solid(50), Frame()
    s.box(f, (0, 0, 2), (35, 36, 34), (DARK, SOOT[1]), 1.5)
    for name, reach in (("+x", 17.5), ("-x", 17.5), ("+y", 18), ("-y", 18)):
        w = f.wall(name, reach)
        s.clad(w.at(0, -7), 30, 13, [OCHRE, OCHRE, ASH], (10, 6.5), .3)
        if name[1] == "x":
            s.windows(w.at(0, 8), 26, 8, OFFICE, ASH, 7.)
        else:
            s.radiator(w.at(0, 7), 26, 12, BRASS)
    for x in (-16, 16):
        for y in (-16.5, 16.5):
            s.box(f, (x, y, 0), (4.4, 4.4, 41), IRON, .5)
            s.box(f, (x*1.08, y*1.08, -19), (6, 6, 4), STRIPE, .5)
            s.beam(f.p(x, y, -19), f.p(x*.45, y*.45, -40), 2., 2., IRON, .2)
    s.box(f, (0, 0, 20), (37, 38, 2.4), OCHRE, .5)
    s.lathe(f, [(8, 21), (8, 24), (6, 26)], IRON, 18)
    s.mast(f.at(10, 11, 21), 15, BRIGHT, RED)
    s.lathe(f, [(7, -21), (7, -24), (4.2, -25), (4.2, -52), (6.6, -53), (6.6, -58), (0, -64)][::-1], BRIGHT, 18)
    for i in range(16):  # Flights of the auger.
        a, z = 60*i, -27 - 1.55*i
        s.loop(f.turn("z", a), 4, 9.4, z, z + .7, IRON, 3, (0, 62))
    s.loop(f, 7, 10.4, -31, -28.6, OCHRE, 18, bevel=.4)
    s.lamps(f.wall("+x", 18.5, 0, 17.4), 28, SODIUM, 7., (4, 1, .4))
    s.lamps(f.wall("-x", 18.5, 0, 17.4), 28, SODIUM, 7., (4, 1, .4))
    return s


def site_sieve():
    """An ore sieve. The open frame holds a screen drum on four rollers."""
    s, f = Solid(51), Frame()
    g = Frame((0, 0, 0), (0, 1, 0), (0, 0, 1), (1, 0, 0))
    for k in range(4):
        h = f.turn("x", 90*k)
        s.box(h, (0, 0, 32), (27, 46, 12), (DARK, SOOT[1]), 1.)
        for name in ("+x", "-x"):
            s.clad(h.wall(name, 13.5, 0, 32), 44, 11, [OCHRE, ASH, SLATE], (11, 11), .3, dict(plate=6, louvre=2, service=3))
        s.clad(h.wall("+z", 38), 44, 25, [SLATE, SOOT], (15, 12), .4)
        c = h.turn("x", 45)
        s.box(c, (0, 0, 44), (33, 17, 9), OCHRE if k % 2 else IRON, 1.)
        s.box(c, (0, 0, 36), (20, 7, 16), IRON, .6)
        s.tube(c.p(-9, 0, 28), c.p(9, 0, 28), 3., BRASS, 14)
        for x in (-14.6, 14.6):
            s.box(c, (x*1.1, 0, 44), (1, 9, 3), SODIUM)
    for z in (-10, 0, 10):
        s.loop(g, 21.6, 24.3, z - 1., z + 1., IRON, 40, bevel=.3)
    for i in range(40):  # Screen bars.
        a = math.tau*i/40
        s.beam(f.p(-10, 23*math.cos(a), 23*math.sin(a)), f.p(10, 23*math.cos(a), 23*math.sin(a)), .7, .7, BRIGHT, up=(1, 0, 0))
    return s


def site_bunks():
    """Three berthing cans of four bunks on a service spine."""
    s, f = Solid(52), Frame()
    s.truss(Frame((14, 0, 0), (0, 1, 0), (-1, 0, 0), (0, 0, 1)), 86, 10, 12, 8, IRON, IRON, 1.6)
    s.tube((14, -42, 0), (14, 42, 0), 3., BRASS, 12)
    for k in range(3):
        g = f.at(0, (k - 1)*26, 0)
        s.lathe(g, [(5, -25.5), (8.4, -23), (9.4, -20), (9.4, 20), (8.4, 23), (5, 25.5)], (DARK, SOOT[1]), 24)
        for z0 in (-19.5, -9.6, .3, 10.2):
            for i in range(5):
                ink = shade(s.rng.choice([BONE, BONE, ASH, OCHRE]), s.rng.uniform(.8, 1.05))
                s.loop(g, 9.3, 10.1, z0, z0 + 9.3, ink, 4, (72*i + 1, 72*i + 71), .2)
            w = g.wall("-x", 10, 0, z0 + 5)
            s.windows(w, 5.4, 3.8, OFFICE, ASH, 9.)
        for z in (-20.5, 20.5):
            s.loop(g, 8.6, 10.7, z - .8, z + .8, IRON, 24, bevel=.3)
        s.box(g, (9.5, 0, 0), (5, 7, 9), IRON, .5)
        s.lathe(g, [(3, 25), (3, 27.5), (2, 28)], IRON, 12)
        s.railing(g.at(0, 0, 24).wall("-x", 9), 14, OCHRE, 4.)
        s.box(g, (-11, 0, 22), (1, 5, 1.4), RED if k == 1 else SODIUM)
    return s


def site_iris():
    """The bridge of the tender Iris, torn off behind the wheelhouse."""
    s, f = Solid(53), Frame()
    s.prism(f.turn("z", 90), octagon(31, 22, 6), 80, (DARK, SOOT[1]))
    for i in range(8):
        y = -35 + i*10
        s.prism(f.at(0, y).turn("z", 90), octagon(32.5, 23.4, 6.4), 1.4, IRON)
        for name in ("+z", "-z"):
            if s.rng.random() < .8 and i < 7:
                s.clad(f.wall(name, 11, y + 5), 8, 19, [BONE, ASH], (8, 10), .3)
    for name in ("-x", "+x"):
        w = f.wall(name, 15.6)
        s.windows(w.at(0, 2.6), 62, 5.6, (GLASS, paint("35505c")) if name == "+x" else OFFICE, BONE, 6.)
        s.box(w, (0, 7, 1.), (74, 2, 3), PRIMER, .4, "-z")
        s.clad(w.at(0, -5), 74, 6, [BONE, ASH, PRIMER], (9, 6), .3)
    for i in range(18):  # Torn frames at both ends.
        side = 1 if i % 2 else -1
        a = math.tau*i/18
        p = (14.5*math.cos(a), side*39, 10.4*math.sin(a))
        s.beam(f.p(*p), f.p(p[0] + s.rng.uniform(-2, 2), side*s.rng.uniform(41, 47), p[2] + s.rng.uniform(-2, 2)), 1.2, .8, PRIMER, .1)
    s.box(f, (0, 0, -24), (28, 33, 27), (DARK, SOOT[1]), 1.6)
    for name, reach in (("+x", 14), ("-x", 14), ("+y", 16.5), ("-y", 16.5)):
        s.clad(f.wall(name, reach, 0, -24), 26, 24, [BONE, SLATE, PRIMER], (9, 8), .35, dict(plate=6, service=4, bare=3, louvre=2))
    s.mast(f.at(4, 14, 11), 19, BRIGHT)
    s.dish(f.at(-3, -16, 14).turn("y", 50).turn("x", 20), 7, BONE, IRON)
    s.lamps(f.wall("-x", 17.6, 0, 9.4), 40, RED, 13., (3, .9, .4))
    return s


def site_cradle():
    """Cradle 14, a wrecker's crane with its last load still slung."""
    s, f = Solid(54), Frame()
    m = f.at(0, -36, -37)
    s.truss(m.turn("y", 90), 82, 15, 15, 9, OCHRE, IRON, 2.2)
    s.box(m, (0, 0, -38), (17, 18, 8), STRIPE, .8)
    s.box(m, (0, 0, -20), (14, 14, 16), SOOT, .7)
    s.radiator(m.wall("-x", 7.2, 0, -20), 12, 14, BRASS)
    s.truss(Frame((0, 0, 0), (0, 1, 0), (-1, 0, 0), (0, 0, 1)), 119, 12, 11, 12, OCHRE, IRON, 1.8)
    s.box(f, (0, -36, 4), (17, 15, 14), OCHRE, 1.)
    s.box(f, (-2, -54, 0), (13, 12, 12), IRON, .8)
    s.box(f, (-8.6, -28, -9), (8, 8, 7), ASH, .6)
    s.windows(f.wall("-x", 12.6, 28, -9), 6.8, 4.8, OFFICE, ASH)
    for dx in (-2, 2):
        for dy in (-3, 3):
            s.box(f, (dx, 39 + dy, -20.5), (.4, .4, 31), BRIGHT)
    s.box(f, (0, 39, -6.4), (10, 11, 3), IRON, .5)
    s.box(f, (0, 39, -41), (9, 15, 8), STRIPE, .8)
    s.pipe([f.p(0, 39, -45), f.p(0, 39, -48), f.p(0, 41.5, -50.4), f.p(0, 39, -52)], .9, IRON)
    s.lamps(f.wall("-x", 7, 0, 7), 104, SODIUM, 17., (4, 1, .4))
    s.lathe(f.at(0, 60, 7), [(0, 0), (1.2, .8), (0, 2)], RED, 8)
    return s


def site_decoy():
    """A decoy. It flashes a cruiser's lights from a hull the size of a skiff."""
    s, f = Solid(55), Frame()
    g = Frame((0, 0, 0), (0, 1, 0), (0, 0, 1), (1, 0, 0))
    s.lathe(g, [(5, -18), (10, -15), (12, -8), (12, 8), (9, 14), (4, 18)], SLATE, 20)
    for z in (-9, 0, 9):
        s.loop(g, 11.4, 13, z - .8, z + .8, OCHRE if not z else IRON, 20, bevel=.3)
    for side in (-1, 1):
        s.box(f, (0, side*14, 0), (26, 7, 16), ASH, 1.2)
        s.louvre(f.wall("+y" if side > 0 else "-y", 17.5), 20, 11, BRIGHT, ASH)
        s.windows(f.wall("+z", 8, side*14), 5, 22, OFFICE, ASH)
    s.box(f, (11, -9, 0), (17, 79, 4), SOOT, 1.2)
    for i in range(6):
        y = -9 + (i - 2.5)*13
        s.box(f, (11, y, 0), (18.4, 1.6, 6), IRON, .4)
        s.box(f, (1.8, y + 6, 0), (.8, 7, 1.6), SODIUM if i % 2 else RED)
        if i < 5:
            s.clad(f.wall("+z", 2, y + 6.5, -11), 10, 15, [SLATE, PRIMER], (10, 15), .3)
    for side in (-1, 1):
        s.box(f, (11, -9 + side*39, 0), (19, 3, 9), OCHRE, .7)
    s.mast(f.at(-6, 0, 12), 12, BRIGHT, RED)
    s.lathe(g, [(0, -18), (6, -20), (8, -16)], (SCORCH, paint("4a4038")), 20, caps=False)
    return s


def site_tug():
    """A yard tug slung between two pressure tanks."""
    s, f = Solid(56), Frame()
    s.prism(f, octagon(32, 26, 7), 50, (DARK, SOOT[1]))
    for name, reach in (("+z", 13), ("-z", 13)):
        s.clad(f.wall(name, reach).turn("z", 90), 48, 17, [OCHRE, OCHRE, SLATE], (12, 8.5), .35)
    for x in (-24, -8, 8, 24):
        s.prism(f.at(x), octagon(33.5, 28, 7.4), 2., IRON)
    s.box(f, (-27, 0, 3), (5, 24, 14), OCHRE, 1.2)
    s.windows(f.wall("-x", 29.5, 0, 5), 21, 6, OFFICE, ASH, 5.)
    s.box(f, (-28, 0, -8), (3, 29, 5), STRIPE, .6)
    for side in (-1, 1):
        a, b = (-39 + 13.5, side*30, 0), (39.5, side*30, 0)
        s.tank(f.p(-25.5, side*30, 0), f.p(39, side*30, 0), 9.6, BONE if side > 0 else OCHRE, IRON, 24)
        for x in (-13, 7, 27):
            s.box(f, (x, side*19, 0), (4, 9, 7), IRON, .5)
        s.pipe([f.p(38, side*30, 0), f.p(42, side*30, 0), f.p(42, side*18, 0), f.p(26, side*12, 0)], 1.3, BRASS)
        s.lathe(Frame(f.p(26, side*8, 0), (0, 1, 0), (0, 0, 1), (1, 0, 0)), [(3, 0), (5, 4), (6.4, 10), (5.8, 10), (2, 1)], (SCORCH, paint("6a625a")), 16, caps=False)
    s.mast(f.at(-8, 0, 13), 11, BRIGHT, RED)
    return s


def site_ear():
    """The North Ear, a listening mast in ceramic with two tuning rods."""
    s, f = Solid(57), Frame()
    s.lathe(f, [(3, -55), (6, -50), (9, -20), (9.6, 0), (8, 24), (4, 48), (1.4, 55)], GLAZE, 16)
    for z, r in ((-49, 7.6), (-36, 9), (-20, 10.2), (0, 10.8), (18, 9.8), (35, 7.8), (46, 5.6)):
        s.loop(f, r - 2.4, r, z - 1., z + 1., PALE if z % 2 else BASALT, 16, bevel=.3)
    s.box(f, (0, 0, -1), (21, 22, 7), BASALT, 1.4)
    for name in ("+x", "-x"):
        s.windows(f.wall(name, 10.5, 0, -1), 15, 3.6, (GLASS, paint("bfe9ff")), ASH, 5.)
    for side in (-1, 1):
        g = f.at(0, side*21, 12)
        s.lathe(g, [(1.4, -26), (3.4, -22), (4.2, 0), (3.4, 22), (1.4, 26)], PALE, 12)
        s.loop(g, 3.4, 5, -1.6, 1.6, BASALT, 12, bevel=.4)
        s.loop(g, 4.2, 4.6, 2.2, 2.9, NODE, 12)
        for z in (-12, 0):
            s.beam(f.p(0, side*6, z + 4), g.p(0, -side*2, z + 4), 1.2, 1.2, IRON)
    s.dish(f.at(-9, 0, 25).turn("y", -74), 8, PALE, IRON)
    s.mast(f.at(0, 0, 55), 9, BRIGHT, CYAN)
    return s


def site_chimes():
    """Four resonator pipes cut from relay stock and hung to sound on a tug's wash."""
    s, f = Solid(58), Frame()
    hung = [(0, 0, 0, 64), (-7.27, 24, 6, 58), (6.05, 48, 12, 52), (2.24, 72, 18, 46)]
    s.truss(Frame((0, 36, 37), (0, 1, 0), (-1, 0, 0), (0, 0, 1)), 88, 5, 4, 9, IRON, BRASS, 1.)
    for i, (x, y, z, h) in enumerate(hung):
        g = f.at(x, y, z)
        s.lathe(g, [(4.4, -h/2), (5.3, -h/2 + 1), (5.3, h/2 - 1), (4.4, h/2)], shade(GLAZE if i % 2 else PALE, .95), 18, caps=False)
        s.lathe(g, [(4.4, h/2), (4.4, -h/2)], (DARK, PINE[1]), 18, caps=False)
        for k in (-.3, .12):
            s.loop(g, 5, 5.9, h*k - 1, h*k + 1, BRASS, 18, bevel=.2)
        s.loop(g, 5.2, 5.6, h*.42, h*.42 + .8, NODE, 18)
        for side in (-1, 1):
            s.beam(g.p(side*4, 0, h/2 - .5), f.p(side*1.4, y, 35.4), .4, .4, BRIGHT)
    return s


def site_splice():
    """A cable splice. Two drums pulled the ends together and never let go."""
    s, f = Solid(59), Frame()
    for side in (-1, 1):
        g = Frame((0, side*42, 0), (0, 0, 1), (1, 0, 0), (0, 1, 0))
        for z in (-13, 13):
            s.loop(g, 5, 16.4, z - 1.3, z + 1.3, BASALT, 24, bevel=.5)
            for i in range(8):
                s.box(g.turn("z", 45*i), (11, 0, z*1.13), (9, 1.6, .8), BRASS, .15)
        for i in range(8):
            z = -10 + i*20/7
            s.loop(g, 7, 12.4 + (i % 2)*.5, z - 1.3, z + 1.3, shade(GLAZE, .7 + .08*(i % 3)), 24, bevel=.6)
        s.box(f, (0, side*42, -15), (30, 27, 3), IRON, .5)
        s.box(f, (0, side*(42 + 14.8), 0), (6, 1.4, 6), SODIUM if side > 0 else NODE)
    for x, z in ((-3, -2), (3, -2), (0, 3)):
        s.tube((x, -30, z), (x, 30, z), 2.5, shade(GLAZE, .75), 12, caps=False)
    s.loop(Frame((0, 0, 0), (0, 0, 1), (1, 0, 0), (0, 1, 0)), 5.6, 7, -9, 9, PALE, 20, bevel=.5)
    for y in (-8, 0, 8):
        s.loop(Frame((0, y, 0), (0, 0, 1), (1, 0, 0), (0, 1, 0)), 6.6, 7.6, -.8, .8, BRASS, 20)
    s.box(f, (0, 0, 7.4), (5, 9, 1.6), NODE)
    return s


CROSS = (LAMP, paint("ff2a1e", .28))


def site_sickbay():
    """A hospital car from the ark. Someone kept a garden at one end."""
    s, f = Solid(60), Frame()
    g = f.turn("z", 90)
    s.prism(g, octagon(32, 27, 7), 86, (DARK, PINE[1]))
    for i in range(8):
        y = -43 + i*86/7
        s.prism(g.at(y), octagon(33.6, 28.6, 7.4), 1.8, BRASS if i % 2 else IVORY)
    for i in range(7):
        y = (i - 3)*86/7
        for name in ("+x", "-x"):
            w = f.wall(name, 16).at(y if name == "+x" else -y, 0)
            if i == 3:
                s.box(w, (0, 0, .5), (10, 11, 1), IVORY, .4, "-z")
                s.box(w, (0, 0, 1.2), (7, 2.2, .5), CROSS)
                s.box(w, (0, 0, 1.2), (2.2, 7, .5), CROSS)
            elif i > 4:
                s.windows(w, 10, 11, GROVE, IVORY, 9.)
            elif i % 2:
                s.windows(w.at(0, 1), 10, 6, CABIN, IVORY, 9.)
            else:
                s.clad(w, 10, 12, [IVORY, CREAM], (10, 6), .3)
        for name in ("+z", "-z"):
            w = f.wall(name, 13.5, y)
            if i > 4 and name == "+z":
                s.windows(w, 10, 16, GROVE, IVORY, 9.)
            else:
                s.clad(w, 10, 17, [IVORY, CREAM, TIN], (10, 8.5), .3)
    for side, name in ((-1, "-y"), (1, "+y")):
        s.box(f, (0, side*44, 0), (24, 2.4, 20), CREAM, .8)
        s.door(f.wall(name, 45), 11, 13, TIN, IVORY, GROW)
    s.mast(f.at(4, -28, 14), 9, BRIGHT, RED)
    return s


def site_condenser():
    """Three condenser columns on a shared header. They still sweat."""
    s, f = Solid(61), Frame()
    for y, h in ((-28, 60), (0, 52), (28, 44)):
        g = f.at(0, y, 0)
        s.lathe(g, [(5, -h/2), (8.6, -h/2 + 3), (8.6, h/2 - 3), (5, h/2)], TIN, 18)
        for i in range(int(h/3.2) - 2):
            z = -h/2 + 5 + i*3.2
            s.loop(g, 8.4, 10.3, z, z + 1.1, (RADIATOR, paint("93a09c")), 18, bevel=.2)
        for i in range(4):
            t = g.turn("z", 90*i + 45)
            s.box(t, (10, 0, 0), (1.4, 2.6, h - 4), IVORY, .4)
        s.loop(g, 8, 10.9, h/2 - 5, h/2 - 2.4, BRASS, 18, bevel=.4)
        s.lathe(g.at(0, 0, h/2), [(2.4, -1), (2.4, 3), (3.4, 3), (3.4, 4)], BRASS, 12)
        s.box(g, (-10.8, 0, -h/2 + 5), (1, 4, 2.4), CYAN)
    for z, r in ((-17, 2.2), (-11, 1.5), (15, 1.6)):
        s.tube((6, -30, z), (6, 30, z), r, BRASS if r < 2 else IRON, 12)
    for y in (-14, 14):
        s.box(f, (3, y, -14), (9, 9, 11), CREAM, .8)
        s.lathe(Frame((-1.6, y, -14), (0, 1, 0), (0, 0, 1), (-1, 0, 0)), [(3, 0), (3, .8), (2.4, 1)], CABIN, 14)
    return s


def site_courier():
    """The mail boat, holds full of undelivered letters."""
    s, f = Solid(62), Frame()
    s.prism(f, octagon(24, 21, 6), 44, (DARK, PINE[1]))
    for x in (-21, -7, 7, 21):
        s.prism(f.at(x), octagon(25.6, 22.6, 6.4), 2.2, BRASS)
    for i, x in enumerate((-14, 0, 14)):
        for name in ("+z", "-z"):
            s.clad(f.wall(name, 10.5, 0, -x if name == "+z" else x), 11, 10.4, [IVORY, FLARE], (11, 10), .3)
        for name in ("+y", "-y"):
            w = f.wall(name, 12, -x if name == "+y" else x)
            (s.windows(w, 10.6, 6, CABIN, IVORY, 9.) if i == 0 else s.clad(w, 10.6, 8.6, [IVORY, FLARE], (11, 9), .3))
    s.box(f, (-23, 0, 1), (5, 17, 13), IVORY, 1.6)
    s.windows(f.wall("-x", 25.4, 0, 3), 14, 5, CABIN, BRASS, 5.)
    for side in (-1, 1):  # Mail holds on both flanks.
        g = f.at(2, side*23, -1)
        s.box(g, (0, 0, 0), (38, 17, 17), (DARK, PINE[1]), 1.)
        for name, reach, w in (("+z", 8.5, 36), ("-z", 8.5, 36)):
            s.clad(g.wall(name, reach).turn("z", 90), w, 16, [FLARE, IVORY, CREAM], (12, 8), .35)
        w = g.wall("+y" if side > 0 else "-y", 8.5)
        s.door(w, 24, 15, TIN, FLARE, GROW)
        s.box(f, (2, side*13, 0), (16, 5, 8), BRASS, .5)
        s.lathe(Frame(g.p(19, 0, 0), (0, 1, 0), (0, 0, 1), (1, 0, 0)), [(3, 0), (5, 2), (6, 6), (5.4, 6), (2, 1)], (SCORCH, paint("6a625a")), 18, caps=False)
    s.mast(f.at(-10, 0, 10), 8, BRIGHT, RED)
    return s


def site_bell():
    """The school bell, a struck triangle in an ivory frame."""
    s, f = Solid(63), Frame()
    corners = [(-19, -19), (19, -19), (0, 17)]
    for k in range(3):
        a, b = corners[k], corners[(k + 1) % 3]
        if k == 2:
            b = (a[0] + (b[0] - a[0])*.86, a[1] + (b[1] - a[1])*.86)  # The open corner.
        s.tube(f.p(0, *a), f.p(0, *b), 2.4, BRASS, 16)
        for t in (.3, .7):
            p = [a[i] + (b[i] - a[i])*t for i in (0, 1)]
            s.lathe(Frame(f.p(0, *p), *(lambda q: (q.y, q.z, q.x))(between((0, *a), (0, *b))[0])), [(3, -1), (3, 1)], IVORY, 16)
    for p in corners[:2] + corners[2:]:
        s.lathe(f.at(0, *p), [(0, -3.2), (3.2, 0), (0, 3.2)], BRASS, 16, caps=False)
    for y in (-23.5, 23.5):
        s.box(f, (0, y, 0), (10, 5, 54), IVORY, 1.)
        s.box(f, (0, y, -26), (15, 6, 4), UMBER, .6)
        s.lamps(f.wall("-x", 5.4, -y, 0).turn("z", 90), 36, GROW, 12., (4, 1., .4))
    s.box(f, (0, 0, 25), (12, 52, 5), IVORY, 1.2)
    s.box(f, (0, 0, -26), (12, 44, 3), UMBER, .8)
    for y in (-1.6, 1.6):
        s.beam(f.p(0, y, 23), f.p(0, 0, 19), .4, .4, BRIGHT)
    s.beam(f.p(-5, 12, -12), f.p(-4, 20, 20), 1.4, 1.4, TIN)  # The striker.
    s.lathe(f.at(-5, 12, -12), [(0, -2.4), (2.4, 0), (0, 2.4)], UMBER, 12, caps=False)
    return s


# Every module, with the collision box it fills in metres. SectorScenery.cpp loads
# them by name. None marks a site or fitting that covers several boxes.
MODULES = {
    "FacHall": (yard_hall, (159, 778, 105)), "FacTower": (yard_tower, (93, 137, 79)),
    "FacRaft": (yard_raft, (216, 814, 43)), "FacCrane": (yard_crane, (44, 39, 271)),
    "FacArm": (yard_arm, (72, 45, 28)), "FacArmLoad": (lambda: yard_arm(True), (72, 45, 28)),
    "FacEngine": (yard_engine, (288, 102, 102)), "FacEngineTorn": (lambda: yard_engine(True), (288, 102, 102)),
    "FacKeel": (ark_keel, (1060, 166, 115)), "FacRail": (ark_rail, (850, 42, 42)),
    "FacCrown": (ark_crown, (341, 140, 108)), "FacBranch": (ark_branch, (96, 760, 56)),
    "FacBoat": (ark_boat, (58, 58, 174)), "FacBoatSpare": (lambda: ark_boat(True), (58, 58, 174)),
    "FacArc240": (lambda: ark_arc(240), None), "FacArc240Dock": (lambda: ark_arc(240, True), None),
    "FacArc208": (lambda: ark_arc(208), None), "FacArc208Dock": (lambda: ark_arc(208, True), None),
    "FacBeaconArm": (beacon_arm, None), "FacTrestle": (mine_trestle, (62, 491, 55)),
    "FacDrill": (site_drill, None), "FacSieve": (site_sieve, None), "FacBunks": (site_bunks, None),
    "FacIris": (site_iris, None), "FacCradle": (site_cradle, None), "FacDecoy": (site_decoy, None),
    "FacTug": (site_tug, None), "FacEar": (site_ear, None), "FacChimes": (site_chimes, None),
    "FacSplice": (site_splice, None), "FacSickbay": (site_sickbay, None),
    "FacCondenser": (site_condenser, None), "FacCourier": (site_courier, None), "FacBell": (site_bell, None),
}
for height in (320, 269, 218, 167, 116):
    MODULES[f"FacReed{height}"] = (lambda h=height: reed((49, 49, h), h, h in (269, 116)), (49, 49, height))
for height in (690, 564, 438, 312):
    MODULES[f"FacReed{height}"] = (lambda h=height: reed((75, 60, h), h), (75, 60, height))


def build(folder):
    """Write every module as a DRB2 mesh and return their names."""
    folder.mkdir(parents=True, exist_ok=True)
    for name, (design, _) in MODULES.items():
        design().write(folder / f"{name}.mesh")
    return list(MODULES)
