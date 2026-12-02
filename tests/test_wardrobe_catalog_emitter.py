#!/usr/bin/env python3
"""Verify generated wardrobe data, bounded sources, and manifest ownership."""
from pathlib import Path
import json
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools.dev.generate_wardrobe_catalog import (  # noqa: E402
    HEADER, MAIN_MODULE, MAX_MODULE_BYTES, render_catalog_modules, write_catalog_sdk,
)


class WardrobeCatalogEmitterTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="northstar-wardrobe-emitter-")
        self.addCleanup(temporary.cleanup)
        self.api = Path(temporary.name) / "api"
        self.api.mkdir()
        self.manifest = {
            "schemaVersion": 1,
            "description": "Unrelated manifest metadata remains intact",
            "modules": ["core/prologue.js", MAIN_MODULE, "character/wardrobe.js", "core/sdk.js"],
        }
        (self.api / "manifest.json").write_text(json.dumps(self.manifest, indent=2) + "\n", encoding="utf-8")

    def sample(self):
        return {
            "schema": "northstar.character.wardrobe.repository.v3",
            "items": [{"id": f"item_{index}", "label": "雪\\\"\n" * 90,
                       "nested": {"__proto__": {"isData": True}}} for index in range(80)],
            "empty": [],
            "bases": [{"id": "base_a"}, {"id": "base_b"}],
            "metadata": {"enabled": False, "message": '"); throw new Error("not code"); //'},
            "__proto__": {"ordinary": "JSON data"},
        }

    def execute(self, modules):
        node = shutil.which("node")
        if node is None:
            self.skipTest("Node is required to execute the generated JavaScript")
        source = b"".join(modules.values()) + b"process.stdout.write(JSON.stringify(WardrobeCatalog));\n"
        result = subprocess.run([node, "-"], input=source, capture_output=True, check=True, timeout=10)
        return json.loads(result.stdout)

    def test_complete_entries_round_trip_with_byte_budget(self):
        catalog = self.sample()
        modules = render_catalog_modules(catalog)
        self.assertGreater(len(modules), 3)
        self.assertEqual(self.execute(modules), catalog)
        for name, data in modules.items():
            self.assertRegex(name, r"^[a-z][a-z_]*/[a-z][a-z_]*[.]js$")
            self.assertLessEqual(len(data.replace(b"\n", b"\r\n")), MAX_MODULE_BYTES)
            self.assertTrue(data.endswith(b"\n"))

    def test_growth_beyond_z_keeps_unique_valid_source_names(self):
        catalog = {f"array_{index}": [index] for index in range(30)}
        modules = render_catalog_modules(catalog)
        self.assertEqual(len(modules), 31)
        self.assertIn("character/wardrobe_catalog_part_aa.js", modules)
        self.assertEqual(self.execute(modules), catalog)

    def test_repeat_is_noop_and_shrink_removes_only_owned_stale_chunks(self):
        catalog = self.sample()
        previous = write_catalog_sdk(self.api, catalog)
        old_bytes = {name: (self.api / name).read_bytes() for name in previous}
        old_times = {name: (self.api / name).stat().st_mtime_ns for name in previous}
        self.assertEqual(write_catalog_sdk(self.api, catalog), previous)
        self.assertEqual({name: (self.api / name).stat().st_mtime_ns for name in previous}, old_times)
        self.assertEqual({name: (self.api / name).read_bytes() for name in previous}, old_bytes)
        unrelated = self.api / "character/wardrobe_catalog_notes.js"
        unrelated.write_text("// Authored notes; not selected by the manifest.\n", encoding="utf-8")
        unselected = self.api / "character/wardrobe_catalog_part_zz.js"
        unselected.write_text(HEADER + "// Not in the manifest-owned group.\n", encoding="utf-8")
        current = write_catalog_sdk(self.api, {"items": [], "metadata": {"same": True}})
        self.assertEqual(current, [MAIN_MODULE])
        self.assertTrue(all(not (self.api / name).exists() for name in set(previous) - set(current)))
        self.assertTrue(unrelated.exists())
        self.assertTrue(unselected.exists())
        manifest = json.loads((self.api / "manifest.json").read_text("utf-8"))
        self.assertEqual(manifest, self.manifest)

    def test_oversized_entry_fails_before_any_output_is_changed(self):
        write_catalog_sdk(self.api, {"items": ["valid"]})
        before = {path.relative_to(self.api): path.read_bytes() for path in self.api.rglob("*") if path.is_file()}
        with self.assertRaisesRegex(ValueError, r"items\[0\].*budget"):
            write_catalog_sdk(self.api, {"items": ["x" * MAX_MODULE_BYTES]})
        after = {path.relative_to(self.api): path.read_bytes() for path in self.api.rglob("*") if path.is_file()}
        self.assertEqual(before, after)

    def test_manifest_and_marker_protect_unrelated_sources(self):
        catalog = {"items": ["one"]}
        collision = self.api / "character/wardrobe_catalog_part_a.js"
        collision.parent.mkdir()
        collision.write_text("// Unrelated authored source.\n", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "unowned catalog fragment"):
            write_catalog_sdk(self.api, catalog)
        self.assertFalse((self.api / MAIN_MODULE).exists())
        self.manifest["modules"].insert(2, "character/wardrobe_catalog_part_a.js")
        (self.api / "manifest.json").write_text(json.dumps(self.manifest), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "unowned catalog fragment"):
            write_catalog_sdk(self.api, {"items": []})
        self.assertEqual(collision.read_text("utf-8"), "// Unrelated authored source.\n")

    def test_verification_accepts_crlf_and_rejects_changed_data(self):
        catalog = {"items": [{"id": "one"}], "empty": []}
        names = write_catalog_sdk(self.api, catalog)
        for name in names:
            target = self.api / name
            target.write_bytes(target.read_bytes().replace(b"\n", b"\r\n"))
        self.assertEqual(write_catalog_sdk(self.api, catalog, verify=True), names)
        changed = self.api / names[-1]
        changed.write_bytes(changed.read_bytes() + b"// Uncomposed edit.\n")
        with self.assertRaisesRegex(ValueError, "stale"):
            write_catalog_sdk(self.api, catalog, verify=True)

    def test_checked_in_catalog_matches_canonical_repository_data(self):
        shared = ROOT / "engine/northstarcpp/resources/sharedAssets"
        repository = shared / "characters/wardrobe/repository.json"
        if not repository.is_file():
            self.skipTest("Canonical wardrobe repository data is unavailable in this checkout")
        catalog = json.loads(repository.read_text("utf-8"))
        write_catalog_sdk(shared / "api", catalog, verify=True)
        self.assertEqual(self.execute(render_catalog_modules(catalog)), catalog)


if __name__ == "__main__":
    unittest.main()
