"""Exercise trial preparation in a disposable checkout without starting Unreal."""
from pathlib import Path
import runpy
import shutil
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

from Unreal import import_cache, trial


class ImportCacheTest(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        root = Path(work.name)
        self.project = root / "Unreal"
        self.tools = self.project / "Tools"
        self.scene = root / "build/ue59/scene"
        self.assets = self.project / "Content/Trial"
        self.engine = root / "Engine"
        self.saved = self.project / "Saved"
        for folder in (self.tools, self.scene, self.assets / "Data", self.engine / "Build",
                       self.saved, self.project / "Source/DorbitEditor"):
            folder.mkdir(parents=True)
        for pattern in ("import_trial.py", "*.hlsl"):
            for path in (trial.PROJECT / "Tools").glob(pattern):
                shutil.copyfile(path, self.tools / path.name)
        self.script = self.tools / "import_trial.py"
        self.sky = self.tools / "sky.hlsl"
        self.cache = self.saved / "TrialImport.json"
        self.ready = self.assets / ".ready"
        self.version = self.engine / "Build/Build.version"
        self.version.write_text("5.9")
        (self.scene / "Waymark.mesh").write_bytes(b"mesh")
        (self.scene / "map1.json").write_text('{"groups":[]}')
        (self.scene / "materials.json").write_text('{"Waymark":[{"style":"station"}]}')
        (self.assets / "Data/map1.json").write_text("{}")
        (self.assets / "Data/collision.json").write_text("{}")
        (self.assets / "M_Orbit.uasset").write_bytes(b"sky")
        self.editor = Mock(return_value="LogPython: DORBIT_TRIAL_IMPORT_OK\n")
        patches = patch.multiple(trial, PROJECT=self.project, SCENE=self.scene, TRIAL=self.assets,
                                 READY=self.ready, SAVED=self.saved, editor_job=self.editor, validate_assets=Mock())
        patches.start()
        self.addCleanup(patches.stop)

    def test_prepare_unchanged_and_forced(self):
        with patch.object(trial, "export") as export, patch.object(trial.radio_bank, "prepare") as bank, \
                patch.object(trial.radio_bank, "prepare_console") as console, \
                patch.object(trial.radio_bank, "prepare_fonts") as fonts, \
                patch.object(trial, "build") as build, patch.object(trial, "engine_dir", return_value=self.engine):
            trial.prepare(self.engine)
            trial.prepare(self.engine)
            self.editor.assert_called_once()
            with patch.object(sys, "argv", ["trial.py", "prepare", "--full"]):
                trial.main()
            self.assertEqual(self.editor.call_count, 2)
            for step in (export, bank, fonts, console, build):
                self.assertEqual(step.call_count, 3)
            self.assertNotIn("-DorbitRecipes", str(self.editor.call_args))

    def test_first_flight_input_settings_do_not_invalidate_import(self):
        config = self.project / "Config"
        config.mkdir()
        engine = config / "DefaultEngine.ini"
        engine.write_text("original")
        trial.import_assets(self.engine)
        self.editor.reset_mock()
        (config / "DefaultInput.ini").write_text("generated bindings")
        trial.import_assets(self.engine)
        self.editor.assert_not_called()
        engine.write_text("modified")
        trial.import_assets(self.engine)
        self.editor.assert_called_once()
        self.assertNotIn("-DorbitRecipes", str(self.editor.call_args))

    def test_shader_only_executes_orbit_and_reuses_textures(self):
        trial.import_assets(self.engine)
        self.sky.write_text("new shader")
        ue = Mock()
        ue.SystemLibrary.get_engine_version.return_value = "5.9.0"
        ue.Texture2D = Mock
        ue.EditorAssetLibrary.does_asset_exist.return_value = True
        ue.MaterialEditingLibrary.recompile_material.return_value = []

        def editor(*args):
            self.assertEqual(args[-1], "-DorbitRecipes=orbit")
            ue.SystemLibrary.get_command_line.return_value = " ".join(map(str, args))
            with patch.dict(sys.modules, unreal=ue):
                runpy.run_path(str(self.script), run_name="__main__")
            return ue.log.call_args.args[0]

        self.editor.side_effect = editor
        trial.import_assets(self.engine)
        trial.import_assets(self.engine)
        self.assertEqual(self.editor.call_count, 2)
        ue.DorbitMeshLibrary.import_trial_mesh.assert_not_called()
        ue.AssetImportTask.assert_not_called()
        ue.EditorAssetLibrary.save_loaded_asset.assert_called_once()
        loaded = [call.args[0] for call in ue.EditorAssetLibrary.load_asset.call_args_list]
        self.assertIn("/Game/Trial/M_Orbit", loaded)
        self.assertIn("/Game/Trial/vapour", loaded)

    def test_dependencies(self):
        old, before = import_cache.importer_keys(self.tools)
        source = self.script.read_text(encoding="utf-8")
        for helper, expected in [
                ("particle_heat", {"rocket_wake", "fragment_material", "ejecta_materials"}),
                ("alien_surface", {"alien_hull"}),
                ("hull_damage", {"orchard", "alien_hull"})]:
            with self.subTest(helper=helper):
                lines = source.splitlines()
                index = next(i for i, line in enumerate(lines) if line.startswith(f"def {helper}("))
                lines.insert(index + 1, "    changed = True")
                self.script.write_text("\n".join(lines), encoding="utf-8")
                base, after = import_cache.importer_keys(self.tools)
                self.assertEqual(base, old)
                self.assertEqual({name for name in before if before[name] != after[name]}, expected)

    def test_arch_edit_rebuilds_only_its_mesh_and_material(self):
        trial.import_assets(self.engine)
        source = self.script.read_text(encoding="utf-8")
        self.assertIn("steps, sides = 80, 36", source)
        self.script.write_text(source.replace("steps, sides = 80, 36", "steps, sides = 81, 36"), encoding="utf-8")
        ue = Mock()
        ue.SystemLibrary.get_engine_version.return_value = "5.9.0"
        ue.Texture2D = Mock
        ue.EditorAssetLibrary.does_asset_exist.return_value = True
        ue.MaterialEditingLibrary.recompile_material.return_value = []

        def editor(*args):
            self.assertEqual(args[-1], "-DorbitRecipes=sylith_arch")
            ue.SystemLibrary.get_command_line.return_value = " ".join(map(str, args))
            with patch.dict(sys.modules, unreal=ue):
                runpy.run_path(str(self.script), run_name="__main__")
            return ue.log.call_args.args[0]

        self.editor.side_effect = editor
        trial.import_assets(self.engine)
        ue.DorbitMeshLibrary.import_trial_mesh.assert_called_once()
        self.assertEqual(ue.DorbitMeshLibrary.import_trial_mesh.call_args.args[1], "SylithArch")
        ue.EditorAssetLibrary.save_loaded_asset.assert_called_once()

    def test_shader_groups_and_unknown_dispatch(self):
        base, before = import_cache.importer_keys(self.tools)
        for shader, group in [("plate", "docks"), ("waymark", "surface"), ("basalt", "basalt"),
                              ("salvage", "dressing"), ("sky", "orbit")]:
            with self.subTest(shader=shader):
                path = self.tools / (shader + ".hlsl")
                original = path.read_bytes()
                path.write_bytes(b"edited")
                current, after = import_cache.importer_keys(self.tools)
                self.assertEqual(current, base)
                self.assertEqual({name for name in before if before[name] != after[name]}, {group})
                path.write_bytes(original)
        source = self.script.read_text(encoding="utf-8")
        for change in (source.replace('material("M_Orbit"', 'material("M_Renamed"'),
                       source.replace("run_recipe(docks)", "run_recipe(choose_factory())")):
            self.script.write_text(change, encoding="utf-8")
            self.assertNotEqual(base, import_cache.importer_keys(self.tools)[0])

    def test_package_identity_changes_rebuild_mesh_slots(self):
        source = self.script.read_text(encoding="utf-8")
        for old, new in [('path = f"{DEST}/{name}"', 'path = f"{DEST}/V2_{name}"'),
                         ('create_asset(name, DEST', 'create_asset("V2_" + name, DEST'),
                         ('def surface(name, data):', 'def surface(name, data):\n    name += "_v2"')]:
            with self.subTest(change=new):
                self.script.write_text(source, encoding="utf-8")
                trial.import_assets(self.engine, full=True)
                self.editor.reset_mock()
                self.script.write_text(source.replace(old, new), encoding="utf-8")
                trial.import_assets(self.engine)
                self.editor.assert_called_once()
                self.assertNotIn("-DorbitRecipes", str(self.editor.call_args))

    def test_uncertain_state_requires_full_import(self):
        trial.import_assets(self.engine)
        for path in (self.version, self.scene / "Waymark.mesh", self.assets / "M_Orbit.uasset",
                     self.assets / "Data/map1.json", self.ready, self.cache,
                     self.project / "Source/DorbitEditor/Decoder.cpp", self.tools / "unknown.hlsl",
                     self.project / "trial.py", self.tools / "shared.py", self.tools / "common.hlsli"):
            with self.subTest(path=path):
                original = path.read_bytes() if path.exists() else None
                path.write_bytes(b"X" * len(original) if original else b"new")
                current = import_cache.inputs(self.project, self.scene, self.engine)
                self.assertIsNone(import_cache.changes(self.cache, current, self.assets))
                if original is None:
                    path.unlink()
                else:
                    path.write_bytes(original)
        self.script.write_text(self.script.read_text(encoding="utf-8").replace("TC_BC7", "TC_NEW"), encoding="utf-8")
        trial.import_assets(self.engine)
        self.assertEqual(self.editor.call_count, 2)
        self.assertNotIn("-DorbitRecipes", str(self.editor.call_args))

    def test_wrong_receipt_or_racing_edit_invalidates_cache(self):
        trial.import_assets(self.engine)
        self.sky.write_text("edited")
        with self.assertRaisesRegex(SystemExit, "did not finish"):
            trial.import_assets(self.engine)
        self.assertFalse(self.ready.exists())
        self.assertFalse(self.cache.exists())
        trial.import_assets(self.engine)
        self.assertNotIn("-DorbitRecipes", str(self.editor.call_args))
        self.sky.write_text("another edit")

        def edit(*args):
            self.sky.write_text("concurrent edit")
            return "DORBIT_MATERIAL_IMPORT_OK orbit"

        self.editor.side_effect = edit
        with self.assertRaisesRegex(SystemExit, "inputs changed"):
            trial.import_assets(self.engine)
        self.assertFalse(self.ready.exists())
        self.assertFalse(self.cache.exists())
