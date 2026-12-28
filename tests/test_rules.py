"""Run the portable game-rule suites on Linux with no engine installation."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


@unittest.skipUnless(sys.platform == "linux", "Native Linux C++17 rule tests")
class GameRulesTest(unittest.TestCase):
    def run_rules(self, name):
        source = Path(__file__).resolve().with_name(name + ".cpp")
        with tempfile.TemporaryDirectory() as work:
            exe = Path(work) / name
            subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-O2",
                            "-fno-exceptions", "-fno-rtti", source, "-o", exe],
                           cwd=work, check=True, timeout=90)
            args = [exe]
            if name in ("flight_autopilot", "map_one_contacts"):
                args.append(source.parents[1] / "Unreal/Server/map1.colliders")
            subprocess.run(args, cwd=work, check=True, timeout=30)

    def test_autopilot(self):
        self.run_rules("flight_autopilot")

    def test_flight_timing(self):
        self.run_rules("flight_timing")

    def test_lasers(self):
        self.run_rules("laser_bay")

    def test_generators(self):
        self.run_rules("generators")

    def test_mender(self):
        self.run_rules("repair_kit")

    def test_research(self):
        self.run_rules("research_rules")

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
