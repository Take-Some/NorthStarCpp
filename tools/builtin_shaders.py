"""Canonical NorthStar built-in shader source catalog.

Authored GLSL/HLSL is stored exclusively under engine/northstarcpp/
builtInShaders/, grouped by renderer backend and rendering subsystem.
Generated SPIR-V C++ headers stay next to their renderer providers because
they are compile-time implementation details and part of the existing ABI.
"""
from __future__ import annotations

import json
from pathlib import Path

REPOSITORY = Path(__file__).resolve().parents[1]
ENGINE = REPOSITORY / "engine" / "northstarcpp"
SOURCE_ROOT = ENGINE / "builtInShaders"
MANIFEST_FILE = SOURCE_ROOT / "shader_manifest.json"


def manifest() -> dict:
    value = json.loads(MANIFEST_FILE.read_text(encoding="utf-8"))
    if value.get("version") != 1 or not isinstance(value.get("sources"), list):
        raise ValueError("Unsupported builtInShaders manifest version")
    seen_paths: set[str] = set()
    seen_legacy: set[str] = set()
    for source in value["sources"]:
        key, legacy = source["path"], source.get("legacy")
        if key in seen_paths or (legacy is not None and legacy in seen_legacy) or ".." in Path(key).parts:
            raise ValueError(f"Invalid or duplicate built-in shader: {key}")
        if source["api"] not in ("vulkan", "d3d12", "d3d11"):
            raise ValueError(f"Unrecognized renderer backend: {key}")
        if not key.startswith(source["api"] + "/"):
            raise ValueError(f"Backend mismatch in shader catalog: {key}")
        seen_paths.add(key)
        if legacy is not None:
            seen_legacy.add(legacy)
    return value


def shader_path(name: str, backend: str = "vulkan") -> Path:
    """Resolve an authored shader by unique basename and target backend."""
    matches = [
        item for item in manifest()["sources"]
        if item["api"] == backend and Path(item["path"]).name == name
    ]
    if len(matches) != 1:
        raise ValueError(
            f"Built-in shader {backend}/{name}: expected 1 entry, "
            f"found {len(matches)}"
        )
    path = SOURCE_ROOT / matches[0]["path"]
    if not path.is_file():
        raise FileNotFoundError(f"Authored built-in shader missing: {path}")
    return path


def validate_layout() -> None:
    """Reject stale duplicates and unregistered authored renderer shaders."""
    sources = manifest()["sources"]
    expected = {SOURCE_ROOT / item["path"] for item in sources}
    for source in sources:
        if source.get("legacy"):
            legacy = ENGINE / source["legacy"]
            if legacy.exists():
                raise RuntimeError(f"Unmigrated or duplicated shader: {legacy}")
    actual = {
        p for p in SOURCE_ROOT.rglob("*")
        if p.is_file() and p.suffix in {".frag", ".vert", ".comp", ".glsl", ".hlsl"}
    }
    extra = actual - expected
    missing = expected - actual
    if extra or missing:
        raise RuntimeError(
            f"Built-in shader catalog mismatch: "
            f"missing={[str(p) for p in sorted(missing)]}, "
            f"unregistered={[str(p) for p in sorted(extra)]}"
        )


if __name__ == "__main__":
    validate_layout()
    print(f"PASS: {len(manifest()['sources'])} built-in shaders in canonical layout")
