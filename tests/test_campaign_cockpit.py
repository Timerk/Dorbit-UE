from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from Unreal import trial


def receipts(channel, part):
    missions = trial.cockpit_missions()
    start, stop = ((0, 46), (46, 64), (64, 64))[part]

    def balance(i):
        return f"revision={i} credits={i*20}"

    rows = [f"OPEN {channel} part={part} step={start} {balance(start)}"]
    for i in range(start, stop):
        rows.append(f"PAGE {channel} {i+1} {missions[i]} {balance(i)}")
        if i == 63:
            rows.append(f"CHOICE {channel}")
        rows.append(f"EARNED {channel} {i+1} tick={i+1} {balance(i+1)}")
    rows.append(f"OK {channel} part={part} step={stop} {balance(stop)}")
    return "\n".join(f"LogTemp: Display: DORBIT_COCKPIT_{row}" for row in rows)


class CampaignCockpitTest(unittest.TestCase):
    def test_orders_saved_receipts_and_choice(self):
        log = receipts("Private", 1)
        for old, new in (("PAGE Private 47", "PAGE Private 48"), ("night_shift", "comms_check"),
                         ("PAGE Private 48", "PAGE Public 48"), ("CHOICE Private", "CHOICE Public"),
                         ("DORBIT_COCKPIT_CHOICE", "REMOVED"), ("tick=51", "tick=50"),
                         ("EARNED Private 63", "EARNED Private 62"), ("credits=920", "credits=921"),
                         ("revision=47", "revision=43"), ("OK Private", "FAIL Private"),
                         ("OPEN Private", "OPEN Public")):
            with self.subTest(old=old), self.assertRaises(SystemExit):
                trial.check_cockpit_log(log.replace(old, new, 1), "Private", 1, trial.cockpit_missions(), (46, 920))
        with self.assertRaises(SystemExit):
            trial.check_cockpit_log(log + "\n" + log, "Private", 1, trial.cockpit_missions(), (46, 920))
        with self.assertRaises(SystemExit):
            trial.check_cockpit_log(receipts("Private", 2), "Private", 2, trial.cockpit_missions(), (64, 0))

    def test_three_processes_per_temporary_pilot(self):
        profiles = []

        def launch(root, output, name, *args):
            def value(key):
                return next(arg.split("=", 1)[1] for arg in args if arg.startswith("-" + key + "="))

            self.assertIn("-DorbitCrew", args)
            self.assertNotIn("-DorbitStoryCheck", args)
            channel, part = value("DorbitCockpit"), int(value("DorbitCampaignPart"))
            profiles.append((Path(value("UserDir")), value("DorbitJourneyId")))
            self.assertTrue(output.is_dir() and profiles[-1][0].is_dir())
            return receipts(channel, part)

        with tempfile.TemporaryDirectory() as folder, patch.object(trial, "SAVED", Path(folder)), \
                patch.object(trial, "require_package"), patch.object(trial.shutil, "copytree"), \
                patch.object(trial, "package_job", side_effect=launch), patch.object(trial, "check_images") as images:
            trial.check_campaign_cockpit()
            self.assertEqual(len(profiles), 6)
            self.assertEqual(len(set(profiles)), 2)
            self.assertNotEqual(profiles[0][0], profiles[3][0])
            self.assertEqual(images.call_count, 6)
            for i in (0, 3):
                self.assertEqual(profiles[i:i+3], [profiles[i]]*3)
                self.assertFalse(profiles[i][0].exists())
                names = []
                for call in images.call_args_list[i:i+3]:
                    self.assertEqual(call.args[0], profiles[i][0] / "Saved")
                    names.extend(call.args[1])
                self.assertEqual(len(set(names)), 75)
                self.assertTrue({"Choice.png", "Reopened.png", "Ending.png"} <= set(names))
                self.assertTrue(all(f"Stage-{n:03d}.png" in names for n in range(1, 65)))


if __name__ == "__main__":
    unittest.main()
