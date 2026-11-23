#!/usr/bin/env python3
"""Build a native NEF8 *proxy preview* from Unreal Editor world metadata.

This is scene-layout visualization ONLY. Unreal mesh instances, actor
rotation, materials, Blueprint behavior, collision and lighting are not
silently translated. Their original references remain in exported JSON.
"""
from __future__ import annotations
import argparse
import json
import math
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))
from tools.dev.scene_binary import encode_legacy_template, validate_nef8_scene

MAX_PROXIES = 2500


def native_position(location: dict) -> tuple[float, float, float]:
    """UE (X-forward,Y-right,Z-up) cm -> NorthStar (X-right,Y-up,Z-forward) m."""
    x = float(location["y"]) / 100.0
    y = float(location["z"]) / 100.0
    z = float(location["x"]) / 100.0
    if not all(math.isfinite(v) and abs(v) < 1_000_000 for v in (x, y, z)):
        raise ValueError("Actor has unsupported position")
    return x, y, z


def proxy_size(actor: dict) -> float:
    bounds = actor.get("bounds_cm") or {}
    extent = bounds.get("extent") or {}
    values = [abs(float(extent.get(k, 0))) / 100 for k in ("x", "y", "z")]
    if not all(math.isfinite(v) for v in values):
        return 0.75
    return min(12., max(.35, max(values) if max(values) else .75))


def clean_label(name: str) -> str:
    # Scene codec enforces a bounded name alphabet for legacy templates.
    value = re.sub(r"[^\w .+\-]", "_", str(name)).strip()
    return value[:72] or "Unnamed"


def convert_world(input_json: Path, output_scene: Path,
                  *, replace_preview: bool = False) -> dict:
    if not input_json.is_file():
        raise FileNotFoundError(input_json)
    doc = json.loads(input_json.read_text("utf-8"))
    if doc.get("schema") != "northstar.unreal_world_export.v1":
        raise ValueError("Not a supported Unreal Editor world export")
    actors = doc.get("actors")
    if not isinstance(actors, list):
        raise ValueError("World export has no actor list")
    lines = [
        "NorthStarCpp.Scene 2",
        'cube "Migration Preview Player" 0 2 0 1.5 4bafd2 1 1',
        'cube "Preview Ground" 0 -2.5 0 10 4c6b55 0 0'
    ]
    skipped = []
    proxies = []
    for index, actor in enumerate(actors):
        meshes = actor.get("meshes", [])
        lights = actor.get("lights", [])
        if not meshes and not lights:
            continue
        if len(proxies) >= MAX_PROXIES:
            skipped.append({"index": index, "reason": "proxy limit"})
            continue
        try:
            x, y, z = native_position(actor["location_cm"])
            size = proxy_size(actor)
        except (KeyError, TypeError, ValueError, OverflowError):
            skipped.append({"index": index, "reason": "invalid transform"})
            continue
        marker = "Light" if lights and not meshes else ("Skeletal" if any(
            "Skeletal" in str(item.get("component", "")) for item in meshes)
            else "Mesh")
        color = {"Mesh": "8796aa", "Skeletal": "b99777", "Light": "e7c16c"}[marker]
        label = f"UE {index:05d} {clean_label(actor.get('name', 'Actor'))}"
        lines.append(f'cube "{label}" {x:.6g} {y:.6g} {z:.6g} {size:.6g} {color} 0 0')
        proxies.append({
            "proxy_entity": label, "source_actor": actor.get("path", ""),
            "source_class": actor.get("class", ""), "original_meshes": meshes,
            "original_lights": lights, "rotation_preserved_in_source_json": True
        })
    raw = encode_legacy_template("\n".join(lines) + "\n")
    component_count = validate_nef8_scene(raw)
    output_scene.parent.mkdir(parents=True, exist_ok=True)
    if output_scene.exists() and not replace_preview:
        raise FileExistsError("Refusing to overwrite existing scene: " + str(output_scene))
    output_scene.write_bytes(raw)
    report = {
        "schema": "northstar.unreal_world_proxy_preview.v1",
        "source_world": doc.get("map", ""),
        "scene": str(output_scene),
        "source_actors": len(actors), "proxy_actors": len(proxies),
        "skipped": skipped,
        "native_components": component_count,
        "not_converted": [
            "geometry", "material graphs", "textures", "Blueprint logic",
            "animation", "rigs", "lighting", "collision", "actor rotation"
        ],
        "mapping": {"x": "ue_y_cm / 100", "y": "ue_z_cm / 100",
                    "z": "ue_x_cm / 100"},
        "proxies": proxies
    }
    report_path = output_scene.with_suffix(".migration.json")
    report_path.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n",
                           encoding="utf-8")
    return {"scene": str(output_scene), "source_actors": len(actors),
            "proxies": len(proxies), "components": component_count,
            "skipped": len(skipped), "report": str(report_path)}


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--world", type=Path, required=True)
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--replace-preview", action="store_true")
    a = p.parse_args(argv)
    try:
        result = convert_world(a.world, a.output, replace_preview=a.replace_preview)
    except (OSError, ValueError, TypeError) as exc:
        p.exit(2, "Preview import failed: " + str(exc) + "\n")
    print(json.dumps(result, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
