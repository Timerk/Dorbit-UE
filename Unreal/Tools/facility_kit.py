"""Metre-scale construction primitives for facilities.py. Plain Python, no engine or assets.

Points use Unreal's axes in metres: X forward, Y right, Z up. Every face carries a
finish number and its paint. UVs are metres along the part, so one shader can lay
plating, windows and weather at a believable size on any module.
"""
from array import array
import math
import random
import struct
import sys

# facility.hlsl reads these numbers from the vertex alpha.
(PLATE, SERVICE, DECK, STEEL, COPPER, GLASS, GARDEN, LAMP,
 HAZARD, RADIATOR, CERAMIC, SCORCH, DARK) = range(13)
MAGIC = 0x44524232  # DRB2, the format export_scene.gd writes.


def paint(code, gain=1.):
    """An sRGB swatch in linear light."""
    channels = [int(code[i:i+2], 16) / 255 for i in (0, 2, 4)]
    return tuple(gain * (c / 12.92 if c <= .04045 else ((c + .055) / 1.055) ** 2.4) for c in channels)


def shade(ink, amount):
    return ink[0], tuple(min(1., c * amount) for c in ink[1])


def add(a, b, k=1.):
    return a[0] + b[0]*k, a[1] + b[1]*k, a[2] + b[2]*k


def cross(a, b):
    return a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0]


def unit(v):
    size = math.sqrt(v[0]*v[0] + v[1]*v[1] + v[2]*v[2]) or 1.
    return v[0]/size, v[1]/size, v[2]/size


class Frame:
    """An orthonormal place to build from."""
    __slots__ = ("o", "x", "y", "z")

    def __init__(self, o=(0, 0, 0), x=(1, 0, 0), y=(0, 1, 0), z=(0, 0, 1)):
        self.o, self.x, self.y, self.z = o, x, y, z

    def d(self, a, b, c):
        x, y, z = self.x, self.y, self.z
        return x[0]*a + y[0]*b + z[0]*c, x[1]*a + y[1]*b + z[1]*c, x[2]*a + y[2]*b + z[2]*c

    def p(self, a, b, c):
        return add(self.o, self.d(a, b, c))

    def at(self, a=0, b=0, c=0):
        return Frame(self.p(a, b, c), self.x, self.y, self.z)

    def turn(self, axis, degrees):
        c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
        x, y, z = {"x": ((1, 0, 0), (0, c, s), (0, -s, c)), "y": ((c, 0, -s), (0, 1, 0), (s, 0, c)),
                   "z": ((c, s, 0), (-s, c, 0), (0, 0, 1))}[axis]
        return Frame(self.o, self.d(*x), self.d(*y), self.d(*z))

    def wall(self, side, reach=0., a=0., b=0.):
        """Stand on one side of a box. X runs along the wall, Y up it and Z out of it."""
        x, y, z = {"+x": ((0, 1, 0), (0, 0, 1), (1, 0, 0)), "-x": ((0, -1, 0), (0, 0, 1), (-1, 0, 0)),
                   "+y": ((-1, 0, 0), (0, 0, 1), (0, 1, 0)), "-y": ((1, 0, 0), (0, 0, 1), (0, -1, 0)),
                   "+z": ((0, 1, 0), (-1, 0, 0), (0, 0, 1)), "-z": ((0, 1, 0), (1, 0, 0), (0, 0, -1))}[side]
        f = Frame(self.o, self.d(*x), self.d(*y), self.d(*z))
        return f.at(a, b, reach)


def between(a, b, up=(0, 0, 1)):
    """A frame at the midpoint whose X axis runs from a to b."""
    x = unit(add(b, a, -1))
    if abs(x[0]*up[0] + x[1]*up[1] + x[2]*up[2]) > .97:
        up = (0, 1, 0) if abs(x[1]) < .9 else (1, 0, 0)
    y = unit(cross(up, x))
    return Frame(tuple((a[i] + b[i])/2 for i in range(3)), x, y, cross(x, y)), math.dist(a, b)


CORNERS = ((-1, -1), (1, -1), (1, 1), (-1, 1))


class Solid:
    def __init__(self, seed=1):
        self.vertices, self.indices, self.count = array("f"), array("I"), 0
        self.rng = random.Random(seed)

    @property
    def triangles(self):
        return len(self.indices) // 3

    def face(self, points, normals, uvs, ink, edge=0.):
        first, (kind, tint) = self.count, ink
        # The shader squares the stored paint, as the docks do. Bytes go further that way.
        r, g, b = (math.sqrt(max(0., c)) for c in tint)
        tag = (kind + .5) / 16
        for i, p in enumerate(points):
            n = normals[i] if len(normals) > 1 else normals[0]
            self.vertices.extend((p[1], p[2], -p[0], n[1], n[2], -n[0], uvs[i][0], uvs[i][1], r, g, b, tag, 1., edge))
        for i in range(1, len(points) - 1):
            self.indices.extend((first, first + i, first + i + 1))
        self.count += len(points)

    def quad(self, points, ink, edge=0., flip=False):
        """A flat metric patch. U follows the first side."""
        u = unit(add(points[1], points[0], -1))
        n = unit(cross(u, add(points[-1], points[0], -1)))
        v, off = cross(n, u), self.drift()
        uvs = []
        for p in points:
            q = add(p, points[0], -1)
            uvs.append((off[0] + sum(q[i]*u[i] for i in range(3)), off[1] + sum(q[i]*v[i] for i in range(3))))
        self.face(points, [tuple(-c for c in n) if flip else n], uvs, ink, edge)

    def sheet(self, points, ink):
        """Loose plate that shows both faces. The material draws only the front of everything."""
        self.quad(points, ink)
        self.quad(points, ink, flip=True)

    def drift(self):
        """Neighbouring parts sample different plating and weather."""
        return self.rng.randrange(0, 23) * 6.8, self.rng.randrange(0, 23) * 5.1

    def box(self, f, c, s, ink, bevel=0., skip=""):
        """A chamfered box. Hidden faces named in skip, such as "-z", are left out."""
        h = [v/2 for v in s]
        gone = {(("xyz".index(name[1])), 1 if name[0] == "+" else -1) for name in skip.split()}
        bevel = min(bevel, .45*min(s))
        if skip == "-z" and bevel:
            return self.plate(f, c, h, ink, bevel)
        off = self.drift()
        axes = (f.x, f.y, f.z)

        def spot(values):
            return f.p(*(c[i] + values[i] for i in range(3)))

        def inset(axis, sign):
            return h[axis] - (bevel if (axis, sign) not in gone else 0.)

        for a in range(3):
            # V stands up the part wherever there is an up.
            u, v = ((1, 2), (0, 2), (0, 1))[a]
            for side in (-1, 1):
                if (a, side) in gone:
                    continue
                points, uvs = [], []
                for su, sv in CORNERS:
                    q = [0., 0., 0.]
                    q[a], q[u], q[v] = side*h[a], su*inset(u, su), sv*inset(v, sv)
                    points.append(spot(q))
                    uvs.append((off[0] + q[u], off[1] + q[v]))
                self.face(points, [tuple(side*k for k in axes[a])], uvs, ink)
        if not bevel:
            return
        for a, b in ((0, 1), (0, 2), (1, 2)):
            e = 3 - a - b
            for sa, sb in CORNERS:
                if (a, sa) in gone or (b, sb) in gone:
                    continue
                points, uvs, normals = [], [], []
                for on, end in ((a, -1), (a, 1), (b, 1), (b, -1)):
                    q = [0., 0., 0.]
                    q[a] = sa*(h[a] - (bevel if on == b else 0.))
                    q[b] = sb*(h[b] - (bevel if on == a else 0.))
                    q[e] = end*inset(e, end)
                    points.append(spot(q))
                    uvs.append((off[0] + q[e], off[1] + (0. if on == a else bevel)))
                    normals.append(tuple((sa if on == a else sb)*k for k in axes[on]))
                self.face(points, normals, uvs, ink, 1.)
        for sx in (-1, 1):
            for sy, sz in CORNERS:
                sign = (sx, sy, sz)
                if any((i, sign[i]) in gone for i in range(3)):
                    continue
                points = [spot([sign[i]*(h[i] - (0. if i == on else bevel)) for i in range(3)]) for on in range(3)]
                self.face(points, [tuple(sign[i]*k for k in axes[i]) for i in range(3)],
                          [off, (off[0] + bevel, off[1]), (off[0], off[1] + bevel)], ink, 1.)

    def plate(self, f, c, h, ink, bevel):
        """A box against a wall. Only its outer rim is chamfered, since that is all the light finds."""
        off = self.drift()
        x, y, z, top = h[0], h[1], c[2] + h[2], h[2] - bevel
        rim = [(sx*x, sy*y) for sx, sy in CORNERS]
        lip = [(sx*(x - bevel), sy*(y - bevel)) for sx, sy in CORNERS]
        self.face([f.p(c[0] + u, c[1] + v, z) for u, v in lip], [f.z], [(off[0] + u, off[1] + v) for u, v in lip], ink)
        for i, (nx, ny) in enumerate(((0, -1), (1, 0), (0, 1), (-1, 0))):
            j, n = (i + 1) % 4, f.d(nx, ny, 0)
            points = [f.p(c[0] + u, c[1] + v, c[2] + w) for (u, v), w in
                      ((rim[i], -h[2]), (rim[j], -h[2]), (rim[j], top), (rim[i], top))]
            a, b = (rim[k][0 if ny else 1] for k in (i, j))
            along = [(off[0] + q, off[1] + v) if ny else (off[0] + v, off[1] + q) for q, v in ((a, 0), (b, 0), (b, 2*h[2]), (a, 2*h[2]))]
            self.face(points, [n], along, ink)
            points = [*points[:1:-1], f.p(c[0] + lip[j][0], c[1] + lip[j][1], z), f.p(c[0] + lip[i][0], c[1] + lip[i][1], z)]
            self.face(points, [n, n, f.z, f.z],
                      [(off[0] + u, off[1] + v) for u, v in (rim[i], rim[j], lip[j], lip[i])], ink, 1.)

    def beam(self, a, b, w, h, ink, bevel=0., up=(0, 0, 1), over=0.):
        f, size = between(a, b, up)
        self.box(f, (0, 0, 0), (size + over, w, h), ink, bevel, "" if bevel else "-x +x")

    def lathe(self, f, profile, ink, n=24, arc=(0., 360.), caps=True):
        """Turn (radius, height[, ink]) about Z. Walk the profile with the solid on its left."""
        off, run = self.drift(), 0.
        whole = abs(arc[1] - arc[0]) > 359.9
        turns = [math.radians(arc[0] + (arc[1] - arc[0])*i/n) for i in range(n + 1)]
        wide = max(point[0] for point in profile)
        for one, two in zip(profile, profile[1:]):
            r0, z0, r1, z1 = one[0], one[1], two[0], two[1]
            coat = two[2] if len(two) > 2 else ink
            size = math.hypot(r1 - r0, z1 - z0)
            if size < 1e-5:
                continue
            out, rise = (z1 - z0)/size, (r0 - r1)/size
            edge = 1. if size < .09*wide and abs(out) > .2 and abs(rise) > .2 else 0.
            for t0, t1 in zip(turns, turns[1:]):
                ring = [(r0, z0, t0, run), (r0, z0, t1, run), (r1, z1, t1, run + size), (r1, z1, t0, run + size)]
                if r0 < 1e-6:
                    ring = ring[1:]
                elif r1 < 1e-6:
                    ring = ring[:3]
                self.face([f.p(r*math.cos(t), r*math.sin(t), z) for r, z, t, _ in ring],
                          [f.d(out*math.cos(t), out*math.sin(t), rise) for *_, t, _ in ring],
                          [(off[0] + t*wide, off[1] + v) for *_, t, v in ring], coat, edge)
            run += size
        if caps and whole:
            for (r, z, *coat), up in ((profile[0], -1), (profile[-1], 1)):
                if r > 1e-6:
                    self.disc(f.at(0, 0, z), r, coat[0] if coat else ink, up, n)

    def disc(self, f, r, ink, up=1, n=24):
        rim = [math.tau*i/n for i in range(n)]
        self.face([f.p(r*math.cos(t), r*math.sin(t), 0) for t in rim], [f.d(0, 0, up)],
                  [(r*math.cos(t), r*math.sin(t)) for t in rim], ink)

    def tube(self, a, b, r, ink, n=10, caps=True, r1=None):
        x, size = between(a, b)
        f = Frame(a, x.y, x.z, x.x)
        self.lathe(f, [(r, 0), (r if r1 is None else r1, size)], ink, n, caps=caps)

    def pipe(self, points, r, ink, n=8):
        for a, b in zip(points, points[1:]):
            self.tube(a, b, r, ink, n, caps=False)
        for p in points[1:-1]:
            self.lathe(Frame(p), [(0, -r*1.25), (r*1.25, 0), (0, r*1.25)], ink, n, caps=False)

    def loop(self, f, r0, r1, z0, z1, ink, n=32, arc=(0., 360.), bevel=0.):
        """A square-section hoop between two radii."""
        b = min(bevel, .4*(r1 - r0), .4*(z1 - z0))
        profile = [(r0, z0), (r1 - b, z0), (r1, z0 + b), (r1, z1 - b), (r1 - b, z1), (r0, z1), (r0, z0)]
        self.lathe(f, profile, ink, n, arc, caps=False)
        if abs(arc[1] - arc[0]) < 359.9:
            for degrees, side in ((arc[0], -1), (arc[1], 1)):
                t = math.radians(degrees)
                self.face([f.p(r*math.cos(t), r*math.sin(t), z) for r, z in profile[:-1]],
                          [f.d(-side*math.sin(t), side*math.cos(t), 0)], profile[:-1], ink)

    def prism(self, f, outline, length, ink, inks=None, ends=True, bevel=0.):
        """Extrude a counterclockwise (y, z) outline along X, centred on the frame."""
        off, run, count = self.drift(), 0., len(outline)
        for i in range(count):
            a, b = outline[i], outline[(i + 1) % count]
            size = math.dist(a, b)
            n = f.d(0, (b[1] - a[1])/size, (a[0] - b[0])/size)
            self.face([f.p(x, *q) for x, q in ((-length/2, a), (length/2, a), (length/2, b), (-length/2, b))], [n],
                      [(off[0] + x, off[1] + run + v) for x, v in ((0, 0), (length, 0), (length, size), (0, size))],
                      inks[i] if inks else ink)
            run += size
        if ends:
            for side in (-1, 1):
                self.face([f.p(side*length/2, *q) for q in outline], [f.d(side, 0, 0)],
                          [(off[0] + q[0], off[1] + q[1]) for q in outline], ink)

    # Assemblies

    def truss(self, f, length, w, h, bays, chord, brace, thick=2.4, faces="yz", bevel=.3):
        """A lattice girder along X. Faces picks which pairs of sides are braced."""
        step, y, z = length/bays, w/2 - thick/2, h/2 - thick/2
        for sy, sz in CORNERS:
            self.box(f, (0, sy*y, sz*z), (length, thick, thick), chord, bevel)
        for i in range(bays + 1):
            x = -length/2 + i*step
            x = max(-length/2 + thick/2, min(length/2 - thick/2, x))
            for s in (-1, 1):
                if "y" in faces:
                    self.beam(f.p(x, s*y, -z), f.p(x, s*y, z), thick*.62, thick*.62, brace, up=f.x)
                if "z" in faces:
                    self.beam(f.p(x, -y, s*z), f.p(x, y, s*z), thick*.62, thick*.62, brace, up=f.x)
            if i == bays:
                break
            a, b, lean = x, -length/2 + (i + 1)*step, 1 if i % 2 else -1
            for s in (-1, 1):
                if "y" in faces:
                    self.beam(f.p(a, s*y, -lean*z), f.p(b, s*y, lean*z), thick*.55, thick*.55, brace, up=f.y)
                if "z" in faces:
                    self.beam(f.p(a, -lean*s*y, s*z), f.p(b, lean*s*y, s*z), thick*.55, thick*.55, brace, up=f.z)
            if "y" in faces:
                for sz in (-1, 1):  # Gussets where the braces land.
                    for s in (-1, 1):
                        self.box(f, (x, s*(w/2 + .1), sz*z), (thick*2.6, .5, thick*1.7), chord)

    def lamps(self, f, length, ink, every=9., size=(5., 1.1, .5)):
        """Separate fittings on a dark rail read as a structure's scale, a single strip does not."""
        self.box(f, (0, 0, .15), (length, size[1]*1.7, .3), (DARK, paint("20262d")))
        count = max(1, int(length/every))
        for i in range(count):
            self.box(f, ((i + .5 - count/2)*length/count, 0, .35 + size[2]/2), (size[0], size[1], size[2]), ink, 0., "-z")

    def railing(self, f, length, ink, every=6.):
        for height in (.6, 1.2):
            self.box(f, (0, height, 0), (length, .16, .16), ink)
        count = max(1, int(length/every))
        for i in range(count + 1):
            self.box(f, ((i/count - .5)*length, .6, 0), (.2, 1.2, .2), ink)

    def walkway(self, f, length, width, ink, trim):
        """A ledge standing out from a wall, with brackets below and a rail outside."""
        self.box(f, (0, 0, width/2), (length, .7, width), ink)
        self.railing(f.at(0, .35, width - .2), length, trim)
        for i in range(max(2, int(length/12))):
            x = (i + .5)/max(2, int(length/12))*length - length/2
            self.beam(f.p(x, -.3, width*.85), f.p(x, -width*.8, 0), .45, .45, ink)

    def pipes(self, f, length, radii, inks, clamp=None, gap=.6):
        """Conduits along X, stacked down the wall."""
        y = 0.
        for i, r in enumerate(radii):
            y -= r
            self.tube(f.p(-length/2, y, r + .5), f.p(length/2, y, r + .5), r, inks[i % len(inks)], 10)
            y -= r + gap
        for i in range(max(1, int(length/16)) if clamp else 0):
            x = (i + .5)/max(1, int(length/16))*length - length/2
            self.box(f, (x, y/2, max(radii) + .4), (1.1, -y + .8, 2*max(radii) + .9), clamp, 0., "-z")

    def windows(self, f, w, h, glass, frame, every=11.):
        """A glazed gallery behind a proud surround. The shader draws the panes and lit rooms."""
        lip = min(1.1, h*.16)
        self.box(f, (0, 0, .1), (w - lip, h - lip, .2), glass, 0., "-z")
        for s in (-1, 1):
            self.box(f, (0, s*(h - lip)/2, .65), (w, lip, 1.3), frame, .25, "-z")
            self.box(f, (s*(w - lip)/2, 0, .65), (lip, h - 2*lip, 1.3), frame, 0., "-z -y +y")
        count = int(w/every)
        for i in range(1, count):
            self.box(f, ((i/count - .5)*w, 0, .45), (.7, h - 2*lip, .9), frame, 0., "-z -y +y")

    def louvre(self, f, w, h, ink, frame, pitch=1.5):
        self.box(f, (0, 0, .05), (w, h, .1), (DARK, paint("11161c")), 0., "-z")
        for s in (-1, 1):
            self.box(f, (0, s*(h/2 - .35), .55), (w, .7, 1.1), frame, .2, "-z")
            self.box(f, (s*(w/2 - .35), 0, .55), (.7, h - 1.4, 1.1), frame, 0., "-z -y +y")
        count = max(2, int((h - 1.4)/pitch))
        for i in range(count):
            y = (i + .5)/count*(h - 1.4) - h/2 + .7
            self.sheet([f.p(-w/2 + .7, y - .45, .95), f.p(w/2 - .7, y - .45, .95), f.p(w/2 - .7, y + .5, .15),
                        f.p(-w/2 + .7, y + .5, .15)], ink)

    def door(self, f, w, h, ink, frame, lamp):
        """A pair of blast doors in a hazard-striped portal."""
        stripe = (HAZARD, paint("d49a2a"))
        self.box(f, (0, 0, .1), (w, h, .2), (DARK, paint("0d1116")), 0., "-z")
        t = max(1.2, .05*min(w, h))
        for s in (-1, 1):
            self.box(f, (s*(w/2 - t/2), 0, 1.3), (t, h, 2.6), frame, .35, "-z")
            leaf = w/2 - t - .15
            self.box(f, (s*(leaf/2 + .15), -t/2, .6), (leaf, h - t, 1.), ink, .2, "-z")
            for i in range(3):
                self.box(f, (s*(leaf/2 + .15), (i - 1)*h*.28 - t/2, 1.3), (leaf*.9, h*.05, .5), frame, 0., "-z")
        self.box(f, (0, h/2 - t/2, 1.5), (w, t, 3.), stripe, .3, "-z")
        self.box(f, (0, -h/2 + .5, 1.2), (w - 2*t, 1., 2.2), stripe, 0., "-z")
        self.box(f, (0, h/2 - t/2, 3.3), (w*.4, t*.4, .7), lamp, 0., "-z")

    def radiator(self, f, w, h, frame, ink=None):
        self.box(f, (0, 0, .5), (w - 2, h - 2, 1.), ink or (RADIATOR, paint("5b6670")), .1, "-z")
        for s in (-1, 1):
            self.tube(f.p(-w/2, s*(h/2 - .8), .9), f.p(w/2, s*(h/2 - .8), .9), .9, frame, 8)
        for i in range(max(2, int(w/8)) + 1):
            self.box(f, ((i/max(2, int(w/8)) - .5)*(w - 1.4), 0, .8), (.7, h - 1, 1.5), frame, 0., "-z")

    def tank(self, a, b, r, ink, band, n=20):
        """A pressure vessel with domed ends in two saddles."""
        x, size = between(a, b)
        f = Frame(a, x.y, x.z, x.x)
        dome = min(r*.55, size*.2)
        self.lathe(f, [(0, 0), (r*.55, dome*.16), (r*.87, dome*.5), (r, dome), (r, size - dome),
                       (r*.87, size - dome*.5), (r*.55, size - dome*.16), (0, size)], ink, n)
        for at in (.24, .5, .76):
            self.loop(f, r*.98, r*1.05, size*at - r*.07, size*at + r*.07, band, n)
        self.lathe(f, [(r*.2, size), (r*.2, size + r*.14)], band, 10)

    def mast(self, f, height, ink, lamp=None, arms=3):
        self.lathe(f, [(height*.035, 0), (height*.03, height*.12), (height*.012, height*.14), (height*.006, height)], ink, 6)
        for i in range(arms):
            z, w = height*(.45 + .17*i), height*(.13 - .03*i)
            self.box(f.turn("z", 60*i), (0, 0, z), (w, .3, .3), ink)
        if lamp:
            self.lathe(f.at(0, 0, height), [(0, -.8), (.8, 0), (0, .8)], lamp, 6)

    def dish(self, f, r, ink, frame, n=20):
        bowl = [(r*k, r*.32*k*k) for k in (0., .25, .5, .75, 1.)]
        self.lathe(f, bowl, frame, n, caps=False)
        self.lathe(f.at(0, 0, .35), bowl[::-1], ink, n, caps=False)
        for i in range(3):
            t = math.tau*i/3
            self.beam(f.p(r*.8*math.cos(t), r*.8*math.sin(t), r*.2), f.p(0, 0, r*.75), r*.03, r*.03, frame)
        self.tube(f.p(0, 0, r*.68), f.p(0, 0, r*.84), r*.07, frame, 8)

    def crates(self, f, w, d, h, inks):
        """Containers stowed on a deck, in ISO-like modules twelve metres long."""
        for i in range(max(1, int(w/12.6))):
            for j in range(max(1, int(d/3.4))):
                for k in range(self.rng.randint(0, max(1, int(h/3.1)))):
                    self.box(f, ((i + .5)*12.6 - w/2, (j + .5)*3.4 - d/2, k*3.1 + 1.55), (12, 3, 3),
                             (RADIATOR, shade(self.rng.choice(inks), self.rng.uniform(.75, 1.15))[1]), 0., "-z")

    def clad(self, f, w, h, inks, cell=(15., 10.), gap=.45, mix=None, lift=(.35, 1.1)):
        """Break a wall into fitted plates. Mix weighs plain plates against working ones."""
        rng = self.rng
        mix = mix or dict(plate=10, split=3, louvre=2, service=3, bare=1)
        nx, ny = max(1, round(w/cell[0])), max(1, round(h/cell[1]))
        cw, ch, used = w/nx, h/ny, set()
        for j in range(ny):
            for i in range(nx):
                if (i, j) in used:
                    continue
                a = 2 if i + 1 < nx and (i + 1, j) not in used and rng.random() < .34 else 1
                b = 2 if j + 1 < ny and all((i + k, j + 1) not in used for k in range(a)) and rng.random() < .2 else 1
                used.update((i + p, j + q) for p in range(a) for q in range(b))
                g = f.at((i + a/2)*cw - w/2, (j + b/2)*ch - h/2)
                pw, ph = a*cw - gap, b*ch - gap
                kind = rng.choices(list(mix), list(mix.values()))[0]
                ink = shade(rng.choice(inks), rng.uniform(.84, 1.1))
                t = rng.uniform(*lift)
                if kind == "bare":
                    self.pipes(g.at(0, ph*.3, -.4), pw, (ph*.09, ph*.06, ph*.09), [(STEEL, paint("6c757c")), (COPPER, paint("9b6544"))])
                elif kind == "louvre":
                    self.louvre(g, pw, ph, (STEEL, paint("59636b")), ink, max(1.1, ph/9))
                elif kind == "split":
                    cut = rng.uniform(.3, .7)*pw
                    for lo, hi in ((0, cut - gap/2), (cut + gap/2, pw)):
                        self.box(g, ((lo + hi)/2 - pw/2, 0, t/2), (hi - lo, ph, t), shade(ink, rng.uniform(.88, 1.05)), .22, "-z")
                elif kind == "service":
                    self.box(g, (0, 0, t/2), (pw, ph, t), (SERVICE, ink[1]), .22, "-z")
                    for _ in range(rng.randint(1, 3)):
                        s = rng.uniform(.12, .3)*pw, rng.uniform(.2, .42)*ph, rng.uniform(.8, 2.2)
                        self.box(g, (rng.uniform(-.33, .33)*pw, rng.uniform(-.27, .27)*ph, t + s[2]/2), s,
                                 (SERVICE, paint("59626a")), 0., "-z")
                else:
                    self.box(g, (0, 0, t/2), (pw, ph, t), ink, .3, "-z")

    def write(self, path):
        if not self.indices:
            raise ValueError(f"No geometry for {path}")
        data = [self.vertices, self.indices]
        if sys.byteorder != "little":
            data = [array(part.typecode, part) for part in data]
            for part in data:
                part.byteswap()
        path.write_bytes(struct.pack("<IIII", MAGIC, 1, self.count, len(self.indices)) + b"".join(p.tobytes() for p in data))
