import io
from pathlib import Path
import tarfile
import tempfile
import unittest
from unittest.mock import patch

from Unreal import radio_bank as bank
from tools import export_scene


class DialogueTest(unittest.TestCase):
    def test_console_digest_and_unexpected_files(self):
        assets = {Path(name).name: name.encode() for name in bank.ART}
        with tempfile.TemporaryDirectory() as work, patch.object(bank, "from_source", return_value=assets) as load:
            folder = Path(work) / "Console"
            with self.assertRaisesRegex(ValueError, "pinned"):
                bank.prepare_console(folder)
            with patch.object(bank, "ART_DIGEST", bank.digest(assets)):
                bank.prepare_console(folder)
                self.assertTrue(bank.console_ready(folder))
                bank.prepare_console(folder)
                self.assertEqual(load.call_count, 2)
                (folder / "equipment-atlas.png").write_bytes(b"edited")
                self.assertFalse(bank.console_ready(folder))
                (folder / "unexpected").touch()
                with self.assertRaisesRegex(ValueError, "Unexpected files"):
                    bank.prepare_console(folder)

    def test_hud_fonts_include_the_license(self):
        faces = {name: name.encode() for name in bank.FACES}
        with tempfile.TemporaryDirectory() as work, patch.dict(bank.os.environ, DORBIT_SOURCE=work), \
                patch.object(bank, "FONT_DIGEST", bank.digest(faces)), \
                patch.object(bank.subprocess, "check_output", side_effect=faces.values()) as git:
            folder = Path(work) / "Fonts"
            bank.prepare_fonts(folder)
            bank.prepare_fonts(folder)
            self.assertEqual(git.call_count, 3)
            self.assertEqual({p.name for p in folder.iterdir()}, {"Rajdhani-SemiBold.ttf", "Rajdhani-Bold.ttf", "OFL.txt"})
            self.assertTrue(bank.fonts_ready(folder))
            (folder / "OFL.txt").unlink()
            self.assertFalse(bank.fonts_ready(folder))

    def test_selects_only_versioned_voice_lines(self):
        self.assertEqual(bank.REVISION, export_scene.REVISION)
        self.assertEqual(bank.SOURCE, export_scene.SOURCE)
        clips = {f"line_{i}.ogg": f"take-{i}".encode() for i in range(201)}
        names = [f"assets/audio/radio/line_{i}_0123456789.ogg" for i in range(201)]
        ignored = ["assets/audio/radio/trace.ogg", names[0] + ".import", "../line_0_0123456789.ogg"]
        listing = "\n".join(names + ignored).encode()
        data = io.BytesIO()
        with tarfile.open(fileobj=data, mode="w") as archive:
            for name, audio in zip(names, clips.values(), strict=True):
                entry = tarfile.TarInfo(name)
                entry.size = len(audio)
                archive.addfile(entry, io.BytesIO(audio))
        with patch.object(bank, "DIGEST", bank.digest(clips)), \
                patch.object(bank.subprocess, "check_output", side_effect=[listing, data.getvalue()]) as git:
            self.assertEqual(bank.read_bank(Path(".")), clips)
            self.assertEqual(git.call_args.args[0][-201:], names)
        with patch.object(bank.subprocess, "check_output", side_effect=[listing, data.getvalue()]):
            with self.assertRaisesRegex(ValueError, "pinned"):
                bank.read_bank(Path("."))

    def test_staged_bytes_and_filenames_must_match(self):
        clips = {f"line_{i}.ogg": f"take-{i}".encode() for i in range(201)}
        with tempfile.TemporaryDirectory() as work, patch.dict(bank.os.environ, DORBIT_SOURCE=work), \
                patch.object(bank, "read_bank", return_value=clips) as read, \
                patch.object(bank, "DIGEST", bank.digest(clips)):
            folder = Path(work) / "Radio"
            bank.prepare(folder)
            self.assertTrue(bank.ready(folder))
            bank.prepare(folder)
            read.assert_called_once_with(work)
            (folder / "line_2.ogg").write_bytes(b"take-7")
            self.assertFalse(bank.ready(folder))
            (folder / "line_2.ogg").rename(folder / "other.ogg")
            with self.assertRaisesRegex(ValueError, "Unexpected files"):
                bank.prepare(folder)
            self.assertEqual((folder / "other.ogg").read_bytes(), b"take-7")
