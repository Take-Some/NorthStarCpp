#!/usr/bin/env python3
"""Unreal Editor Python bridge for NorthStar migration.

Execute *inside Unreal Editor* with PythonScriptPlugin enabled. The bridge
exports supported uncooked asset classes and world actor metadata to a
separate NorthStar project. Unsupported objects are reported, never faked.
"""
from __future__ import annotations
import json
import os
from pathlib import Path
import traceback


OUT = Path(__file__).resolve().parent / "exports"
SOURCE_MANIFEST = Path(__file__).resolve().parent / "source_manifest.json"
FORMATS = {
    "StaticMesh": (".fbx", "StaticMeshExporterFBX"),
    "SkeletalMesh": (".fbx", "SkeletalMeshExporterFBX"),
    "AnimSequence": (".fbx", "AnimSequenceExporterFBX"),
    "Texture2D": (".png", "TextureExporterPNG"),
    "SoundWave": (".wav", "SoundExporterWAV"),
}


def dump(path: Path, value: object) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def safe_name(value: object) -> str:
    text = str(value).replace("\\", "/").strip("/")
    if not text or any(part in (".", "..") for part in text.split("/")):
        raise ValueError("Unsafe Unreal package path: " + text)
    return "".join(c if c.isalnum() or c in "-_./" else "_" for c in text)


def unreal_class(data) -> str:
    try:
        return str(data.asset_class_path.asset_name)
    except (AttributeError, TypeError):
        return str(data.asset_class)


def properties(obj, names: tuple[str, ...]) -> dict:
    result = {}
    for name in names:
        try:
            value = obj.get_editor_property(name)
            result[name] = str(value) if value is not None else None
        except Exception:
            continue
    return result


def export_asset(unreal, data, root: Path) -> dict:
    asset_class = unreal_class(data)
    package = str(data.package_name)
    result = {"package": package, "class": asset_class, "status": "unsupported"}
    spec = FORMATS.get(asset_class)
    if not spec:
        return result
    extension, exporter_type = spec
    factory = getattr(unreal, exporter_type, None)
    if factory is None:
        result["status"] = "exporter_unavailable"
        return result
    try:
        asset = data.get_asset()
        if not asset:
            raise RuntimeError("AssetRegistry could not load asset")
        rel = Path(safe_name(package.removeprefix("/Game/")) + extension)
        output = root / "assets" / asset_class / rel
        output.parent.mkdir(parents=True, exist_ok=True)
        task = unreal.AssetExportTask()
        task.set_editor_property("object", asset)
        task.set_editor_property("filename", str(output))
        task.set_editor_property("automated", True)
        task.set_editor_property("prompt", False)
        task.set_editor_property("replace_identical", True)
        task.set_editor_property("exporter", factory())
        ok = unreal.Exporter.run_asset_export_task(task)
        if not ok or not output.is_file() or output.stat().st_size == 0:
            raise RuntimeError("No exported output was generated")
        result.update(status="exported", output=output.relative_to(root).as_posix(),
                      bytes=output.stat().st_size)
    except Exception as exc:
        result.update(status="export_failed", error=str(exc)[:500])
    return result


def object_path(value) -> str:
    try:
        return value.get_path_name() if value else ""
    except Exception:
        return ""


def vector(value) -> dict:
    return {"x": float(value.x), "y": float(value.y), "z": float(value.z)}


def serialize_actor(unreal, actor) -> dict:
    row = {
        "name": actor.get_actor_label(),
        "class": actor.get_class().get_name(),
        "path": actor.get_path_name(),
        "location_cm": vector(actor.get_actor_location()),
        "rotation_degrees": {
            "pitch": float(actor.get_actor_rotation().pitch),
            "yaw": float(actor.get_actor_rotation().yaw),
            "roll": float(actor.get_actor_rotation().roll)
        },
        "scale": vector(actor.get_actor_scale3d()),
        "meshes": [],
        "lights": []
    }
    for mesh_type in ("StaticMeshComponent", "SkeletalMeshComponent"):
        klass = getattr(unreal, mesh_type, None)
        if not klass:
            continue
        for component in actor.get_components_by_class(klass):
            mesh = None
            for prop in ("static_mesh", "skeletal_mesh_asset", "skeletal_mesh"):
                try:
                    mesh = component.get_editor_property(prop)
                except Exception:
                    continue
                if mesh:
                    break
            materials = []
            try:
                materials = [object_path(component.get_material(i))
                             for i in range(component.get_num_materials())]
            except Exception:
                pass
            row["meshes"].append({
                "component": component.get_name(), "asset": object_path(mesh),
                "materials": materials,
                "relative_location_cm": vector(component.get_relative_location()),
                "relative_scale": vector(component.get_relative_scale3d())
            })
    for light_type in ("PointLightComponent", "SpotLightComponent",
                       "DirectionalLightComponent"):
        klass = getattr(unreal, light_type, None)
        if klass:
            for comp in actor.get_components_by_class(klass):
                row["lights"].append({
                    "class": light_type,
                    "properties": properties(comp, ("intensity", "light_color", "attenuation_radius"))
                })
    return row


def export_map(unreal, map_package: str, output: Path) -> dict:
    name = safe_name(map_package.removeprefix("/Game/"))
    item = {"map": map_package, "status": "failed"}
    try:
        loader = getattr(unreal.EditorLoadingAndSavingUtils, "load_map", None)
        loaded = loader(map_package) if loader else unreal.EditorLevelLibrary.load_level(map_package)
        if loaded is None:
            raise RuntimeError("Editor could not load level")
        # EditorActorSubsystem is the supported replacement for EditorLevelLibrary.
        subsystem = None
        if hasattr(unreal, "EditorActorSubsystem"):
            subsystem = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
        actors = (subsystem.get_all_level_actors() if subsystem is not None
                  else unreal.EditorLevelLibrary.get_all_level_actors())
        rows = []
        errors = []
        for actor in actors:
            try:
                rows.append(serialize_actor(unreal, actor))
            except Exception as exc:
                errors.append({"actor": object_path(actor), "error": str(exc)[:300]})
        rel = Path("worlds") / (name + ".json")
        dump(output / rel, {
            "schema": "northstar.unreal_world_export.v1",
            "coordinate_system": "Unreal centimeters, X forward, Y right, Z up",
            "map": map_package, "actors": rows, "errors": errors
        })
        item.update(status="exported_metadata", actors=len(rows),
                    errors=len(errors), output=rel.as_posix())
    except Exception as exc:
        item["error"] = str(exc)[:500]
    return item


def main() -> None:
    import unreal
    if not SOURCE_MANIFEST.is_file():
        raise RuntimeError("Missing migration/source_manifest.json")
    source = json.loads(SOURCE_MANIFEST.read_text(encoding="utf-8"))
    OUT.mkdir(parents=True, exist_ok=True)
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    assets = registry.get_assets_by_path("/Game", recursive=True)
    limit = max(1, int(os.environ.get("NORTHSTAR_UE_EXPORT_LIMIT", "100000")))
    asset_result = []
    for data in assets[:limit]:
        asset_result.append(export_asset(unreal, data, OUT))
    maps = []
    for record in source["files"]:
        if record["path"].lower().endswith(".umap") and record["path"].startswith("Content/"):
            package = "/Game/" + record["path"][len("Content/"):-len(".umap")]
            maps.append(export_map(unreal, package, OUT))
    report = {
        "schema": "northstar.unreal_export_report.v1",
        "source": source["source_root"],
        "unreal_version": source["unreal_engine_association"],
        "native_conversion": "NOT COMPLETED; intermediate exports only",
        "assets": asset_result,
        "maps": maps
    }
    dump(OUT / "export_report.json", report)
    ok = sum(1 for a in asset_result if a["status"] == "exported")
    unreal.log(f"[NorthStar Migration] {ok} exported assets, {len(maps)} levels inspected. See export_report.json")


if __name__ == "__main__":
    main()
