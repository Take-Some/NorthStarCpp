"""Focused regressions for non-destructive Unreal project import."""
import json
from pathlib import Path
import tempfile
import unittest

from tools.import_unreal_project import convert, scan
from tools.unreal_world_to_nscn import convert_world, native_position
from tools.dev.projects import ProjectManager
from tools.dev.scene_binary import validate_nef8_scene


class UnrealImportTests(unittest.TestCase):
    def setUp(self):
        self.ctx = tempfile.TemporaryDirectory()
        self.addCleanup(self.ctx.cleanup)
        self.root = Path(self.ctx.name)
        self.source = self.root / "OriginalUE"
        self.output = self.root / "ConvertedNS"
        self.source.mkdir()
        (self.source / "Demo.uproject").write_text(json.dumps({
            "FileVersion": 3,
            "EngineAssociation": "5.7",
            "Modules": [{"Name": "Gameplay", "Type": "Runtime"}],
            "Plugins": [{"Name": "GameplayAbilities", "Enabled": True}]
        }), encoding="utf-8")
        (self.source / "Config").mkdir()
        (self.source / "Config" / "DefaultEngine.ini").write_text(
            "GameDefaultMap=/Game/Maps/Level01.Level01\n"
            "EditorStartupMap=/Game/Maps/EditorMap\n", encoding="utf-8")
        (self.source / "Content" / "Maps").mkdir(parents=True)
        (self.source / "Content" / "Maps" / "Level01.umap").write_bytes(b"unreal binary level")
        (self.source / "Content" / "BP_Player.uasset").write_bytes(b"unreal binary blueprint")

    def test_scan_does_not_misidentify_unreal_assets(self):
        result = scan(self.source, hash_content=True)
        self.assertEqual(result["unreal_engine_association"], "5.7")
        self.assertEqual(result["game_default_map"], "/Game/Maps/Level01")
        self.assertEqual(result["extensions"][".uasset"], 1)
        self.assertEqual(result["extensions"][".umap"], 1)
        self.assertTrue(all("sha256" in record for record in result["files"]))
        self.assertIn("pending", result["status"]["unreal_packages"])

    def test_native_output_valid_and_untouched_original(self):
        before = (self.source / "Content" / "BP_Player.uasset").read_bytes()
        out = convert(self.source, self.output)
        self.assertEqual(out["unreal_packages"], 1)
        self.assertEqual(out["unreal_maps"], 1)
        self.assertGreaterEqual(validate_nef8_scene((self.output / "main.nscn").read_bytes()), 1)
        self.assertEqual((self.source / "Content" / "BP_Player.uasset").read_bytes(), before)
        config = json.loads((self.output / "northstarcpp.project.json").read_text("utf-8"))
        self.assertEqual(config["schema_version"], 1)
        self.assertEqual(config["engine"], "NorthStarCpp")
        self.assertTrue((self.output / "migration" / "unreal_editor_export.py").is_file())
        self.assertTrue((self.output / "assets" / "scripts" / "main.js").is_file())
        manager = ProjectManager(root=self.root / "EngineRoot")
        self.assertEqual(manager.get(self.output).status, "ready")

    def test_refresh_does_not_replace_authored_scene(self):
        convert(self.source, self.output)
        first_scene = (self.output / "main.nscn").read_bytes()
        (self.source / "Content" / "NewItem.uasset").write_bytes(b"other")
        with self.assertRaises(FileExistsError):
            convert(self.source, self.output)
        result = convert(self.source, self.output, refresh=True)
        self.assertTrue(result["refreshed"])
        report = json.loads((self.output / "migration" / "source_manifest.json").read_text("utf-8"))
        self.assertEqual(report["extensions"][".uasset"], 2)
        self.assertEqual((self.output / "main.nscn").read_bytes(), first_scene)


    def test_unreal_world_preview_preserves_provenance(self):
        self.assertEqual(native_position({"x": 100, "y": 200, "z": 300}), (2.0, 3.0, 1.0))
        world = self.root / "exported.json"
        world.write_text(json.dumps({
            "schema": "northstar.unreal_world_export.v1",
            "map": "/Game/Maps/Level01",
            "actors": [
                {"name": "Statue", "path": "/Game/Maps/Level01.Statue",
                 "class": "StaticMeshActor", "location_cm": {"x": 150, "y": 250, "z": 350},
                 "meshes": [{"component": "StaticMesh", "asset": "/Game/SM_Statue"}], "lights": []},
                {"name": "Sun", "path": "/Game/Maps/Level01.Sun",
                 "class": "DirectionalLight", "location_cm": {"x": 0, "y": 0, "z": 500},
                 "meshes": [], "lights": [{"class": "DirectionalLight"}]},
                {"name": "Empty", "path": "/Game/Maps/Level01.Empty",
                 "class": "Actor", "location_cm": {"x": 0, "y": 0, "z": 0},
                 "meshes": [], "lights": []}
            ]
        }), encoding="utf-8")
        scene = self.root / "previews" / "Level01.nscn"
        result = convert_world(world, scene)
        self.assertEqual(result["proxies"], 2)
        self.assertEqual(result["components"], 5)
        report = json.loads(scene.with_suffix(".migration.json").read_text("utf-8"))
        self.assertIn("geometry", report["not_converted"])
        self.assertEqual(report["proxies"][0]["original_meshes"][0]["asset"], "/Game/SM_Statue")
        with self.assertRaises(FileExistsError):
            convert_world(world, scene)

    def test_project_manager_import_method(self):
        manager = ProjectManager(root=self.root / "EngineRoot")
        project = manager.import_unreal(self.source, self.output)
        self.assertTrue(project.can_open)
        self.assertEqual(project.name, "ActionRPG - Unreal Migration")


if __name__ == "__main__":
    unittest.main()
