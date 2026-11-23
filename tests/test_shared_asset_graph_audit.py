"""Fail-closed graph-audit contract on synthetic VFS fixtures (no game files)."""
from pathlib import Path
import json
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/dev"))
import audit_shared_asset_graph as graph


class SharedAssetGraphTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.original_root = graph.ROOT
        graph.ROOT = self.root
        self.addCleanup(setattr, graph, "ROOT", self.original_root)
        self.write("api/manifest.json", json.dumps({
            "modules": ["core/prologue.js", "core/sdk.js"]
        }))
        self.write("api/core/prologue.js", "// prologue")
        self.write("api/core/sdk.js", "// sdk")

    def write(self, name, data):
        file = self.root / name
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(data, encoding="utf8")

    def test_minimal_sdk_graph(self):
        result = graph.audit()
        self.assertEqual(result["errors"], [])
        self.assertEqual(result["counts"]["sdk_modules"], 2)

    def test_rejects_missing_sdk_dependency(self):
        (self.root / "api/core/sdk.js").unlink()
        result = graph.audit()
        self.assertTrue(any("Missing VFS resource" in e for e in result["errors"]))

    def test_rejects_catalog_cycle(self):
        self.write("animations/common/animations.xml",
                   '<AnimationLibrary version="1">'
                   '<Include src="animations/common/animations.xml"/>'
                   '</AnimationLibrary>')
        result = graph.audit()
        self.assertTrue(any("Cyclic/deep" in e for e in result["errors"]))

    def test_rejects_missing_ycd_and_bad_binary(self):
        self.write("animations/common/animations.xml",
                   '<AnimationLibrary version="1">'
                   '<Animation name="idle" source="missing.ycd" clip="idle"/>'
                   '</AnimationLibrary>')
        self.write("animations/bad.ycd", "not a NEF8 container")
        result = graph.audit()
        self.assertTrue(any("Missing VFS resource" in e for e in result["errors"]))
        self.assertTrue(any("Bad YCD NEF8" in e for e in result["errors"]))


if __name__ == "__main__":
    unittest.main()
