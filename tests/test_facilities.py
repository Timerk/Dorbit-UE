"""Check the generated station modules against their colliders and the scenery that places them."""
from pathlib import Path
import math
import re
import struct
import sys
import tempfile
import unittest

ROOT = Path(__file__).parents[1]
sys.path.insert(0, str(ROOT / "Unreal/Tools"))
import facilities
from facility_kit import Frame, Solid, PLATE

SOURCE = ROOT / "Unreal/Source/Dorbit"
PROUD = 9.  # Metres that rails, brackets and door frames may stand outside a collider.
ROOFTOP = 45.  # Masts and dishes reach higher.


def points(solid):
    """Undo the exporter's axis order."""
    v = solid.vertices
    return [(-v[i+2], v[i], v[i+1]) for i in range(0, len(v), 14)]


class FacilitiesTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.solids = {name: design() for name, (design, _) in facilities.MODULES.items()}

    def test_every_large_piece_has_its_module(self):
        layout = (SOURCE / "SectorGeometry.h").read_text(encoding="utf-8")
        sizes = {size for _, size in facilities.MODULES.values() if size}
        pieces = re.findall(r"Part::(\w+), [^;\n]*?\{([\d., ]+)\}\}", layout)
        self.assertGreater(len(pieces), 60)
        for part, text in pieces:
            x, y, z = (float(value) for value in text.split(","))
            if part in {"Ore", "Mill", "Survey", "Ring"} or part == "Spindle" and z < 40:
                continue
            self.assertIn((z, x, y), sizes, part)

    def test_scenery_and_generator_agree(self):
        scenery = (SOURCE / "SectorScenery.cpp").read_text(encoding="utf-8")
        used = set(re.findall(r'TEXT\("(Fac\w+)"\)', scenery))
        used.update(name for name in facilities.MODULES if name.startswith("FacReed"))
        self.assertIn('TEXT("FacReed%d")', scenery)
        self.assertEqual(used, facilities.MODULES.keys())

    def test_modules_fill_their_colliders(self):
        for name, (_, size) in facilities.MODULES.items():
            if not size:
                continue
            with self.subTest(module=name):
                cloud = points(self.solids[name])
                for axis, extent in enumerate(size):
                    low, high = (pick(p[axis] for p in cloud) for pick in (min, max))
                    # Crane falls and torn thrust frames leave their own box on purpose.
                    if not name.startswith("FacArm"):
                        self.assertGreaterEqual(low, -extent/2 - PROUD)
                    self.assertLessEqual(high, extent/2 + (ROOFTOP if axis == 2 else PROUD if name != "FacCrane" else 20))
                    self.assertLess(low, -extent*.46)
                    self.assertGreater(high, extent*.46)

    def test_survey_sites_cover_their_colliders(self):
        layout = (SOURCE / "SectorGeometry.h").read_text(encoding="utf-8")
        scenery = (SOURCE / "SectorScenery.cpp").read_text(encoding="utf-8")
        sections = dict(zip((1, 2, 3, 7), re.split(r"inline std::vector<Piece> \w+\(\)", layout)[1:]))
        for number, body in sections.items():
            sites = [(name, tuple(map(float, at.split(",")))) for which, name, at in
                     re.findall(r'\{(\d), TEXT\("(Fac\w+)"\), \{([-\d.,]+)\}', scenery) if int(which) == number]
            for part, at, size in re.findall(r"Part::(Survey|Spindle), \{([-\d., ]+)\}, \{([\d., ]+)\}\}", body):
                centre, size = (tuple(map(float, text.split(","))) for text in (at, size))
                if part == "Spindle" and size[0] > 40:
                    continue
                name, home = min(sites, key=lambda site: math.dist(site[1], centre))
                with self.subTest(site=name, piece=centre):
                    cloud = points(self.solids[name])
                    middle = -(centre[2] - home[2]), centre[0] - home[0], centre[1] - home[1]
                    half = size[2]/2, size[0]/2, size[1]/2
                    inside = [p for p in cloud if all(abs(p[i] - middle[i]) < half[i] + 6 for i in range(3))]
                    self.assertTrue(inside)
                    for i in range(3):
                        span = max(p[i] for p in inside) - min(p[i] for p in inside)
                        self.assertGreater(span, size[(2, 0, 1)[i]]*.7)

    def test_lane_stays_clear(self):
        # The guide lights are the innermost part of each ring.
        for name in ("FacArc240", "FacArc240Dock", "FacArc208", "FacArc208Dock"):
            radius = float(name[6:9])
            near = min(math.hypot(y, z + radius) for _, y, z in points(self.solids[name]))
            self.assertGreater(near, radius - 38, name)

    def test_budgets_and_vertex_data(self):
        for name, solid in self.solids.items():
            with self.subTest(module=name):
                self.assertLess(solid.triangles, 150000)
                self.assertTrue(all(map(math.isfinite, solid.vertices)))
                for i in range(0, len(solid.vertices), 14*11):
                    normal, paint = solid.vertices[i+3:i+6], solid.vertices[i+8:i+12]
                    self.assertAlmostEqual(math.hypot(*normal), 1., places=3)
                    self.assertTrue(all(0. <= c <= 1. for c in paint))
                    self.assertLess(int(paint[3]*16), 13)

    def test_generation_is_repeatable(self):
        with tempfile.TemporaryDirectory() as folder:
            one, two = (Path(folder) / f"{i}.mesh" for i in (1, 2))
            for path in (one, two):
                facilities.site_bell().write(path)
            data = one.read_bytes()
            self.assertEqual(data, two.read_bytes())
            magic, sections, vertices, indices = struct.unpack("<IIII", data[:16])
            self.assertEqual((magic, sections), (0x44524232, 1))
            self.assertEqual(len(data), 16 + vertices*56 + indices*4)

    def test_box_faces_point_outward(self):
        solid = Solid()
        solid.box(Frame(), (0, 0, 0), (4, 6, 8), (PLATE, (1, 1, 1)), .5)
        cloud, v = points(solid), solid.vertices
        for i in range(0, len(solid.indices), 3):
            a, b, c = solid.indices[i:i+3]
            normal = -v[a*14+5], v[a*14+3], v[a*14+4]
            centre = [sum(cloud[k][axis] for k in (a, b, c)) for axis in range(3)]
            self.assertGreater(sum(n*p for n, p in zip(normal, centre)), 0)


if __name__ == "__main__":
    unittest.main()
