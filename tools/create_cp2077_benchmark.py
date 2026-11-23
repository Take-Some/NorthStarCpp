#!/usr/bin/env python3
"""Create a local NorthStar renderer microbenchmark using already imported CP2077 assets.

The authored street geometry is NOT an extracted Cyberpunk world sector.
The included Mahir Supron model is an existing local native conversion.
Do not distribute generated asset data or publish it to Git.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import shutil
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools.create_abby_pistol_demo import entity
from tools.dev.scene_binary import _text, pack_listfile, read_nef8_scene_records, validate_nef8_scene

SOURCE = ROOT.parent / "Projects" / "KaylaNightCity"
REFERENCE = ROOT.parent / "Projects" / "TerrainExplorerDemo" / "main.nscn"
DEST = ROOT.parent / "Projects" / "CyberpunkRendererBenchmark"
MODEL = "models/mahir_supron/v_standard25_mahir_supron__ext01_body_01.ydr"
TEXTURE = "textures/vehicles/mahir_supron/supron.ytd"
SAFE_CAR_COUNT = 16
STRESS_CAR_COUNT = 96

def _name(blob: bytes) -> str:
    n = struct.unpack_from("<H", blob, 0)[0]
    return blob[2:2 + n].decode("utf-8")

def fixture():
    records = read_nef8_scene_records(REFERENCE.read_bytes())
    names = {"Demo Pawn", "PlayerController", "CharacterMotor", "Camera",
             "SkeletalMesh", "DirectionalLight", "SkyLight"}
    eids = {uid for kind, uid, blob in records if kind == 2 and _name(blob) in names}
    present = {_name(blob) for kind, uid, blob in records if kind == 2 and uid in eids}
    if present != names:
        raise RuntimeError("TerrainExplorerDemo player/camera/light fixtures changed: " + str(names-present))
    return [(kind, uid, blob) for kind, uid, blob in records
            if kind in (2, 7) and uid in eids], max(eids)

def build_scene(car_count: int) -> tuple[bytes, dict]:
    if car_count not in (SAFE_CAR_COUNT, STRESS_CAR_COUNT):
        raise ValueError("Unsupported benchmark preset")
    base, last_id = fixture()
    records = [(1, 0, _text("Night City Renderer Microbenchmark") +
                struct.pack("<fffII", 160.0, 320.0, 1.0, 64, 64)), *base]
    uid = last_id + 1
    count = {"generated_geometry": 0, "imported_car_instances": 0}
    def add(name, x, y, z, size, color, *, asset="", collision=False):
        nonlocal uid
        records.append(entity(name, uid, x, y, z, size, color, 0,
                              asset=asset, collision=collision))
        uid += 1
        count["imported_car_instances" if asset else "generated_geometry"] += 1

    # Scene remains an approximately 120 x 120 metre controlled test area.
    # Keep the same camera/player fixture for both presets. No random sources.
    add("City road ground", 0, -60, 30, 60, 0x24282B, collision=True)
    for side in (-1, 1):
        for index in range(12):
            z = -28 + index * 10
            x = side * 14
            # Two-story repeating facade with a deterministic occlusion pattern.
            for level in range(3):
                add(f"Building {side} {index} {level}", x, level * 9, z,
                    8.5, (0x293443 if level % 2 else 0x41505A))
            for lamp in range(2):
                add(f"Neon strip {side} {index} {lamp}", side * 7.8,
                    3 + lamp * 6, z, .45, (0x16A8C0 if side < 0 else 0xCF3A68))
    for index in range(36):
        z = -27 + index * 3
        add(f"Road lane marking {index}", 0, -0.14, z, .32, 0xF0C36B)
    for index in range(car_count):
        lane = (-1 if index % 2 else 1)
        x = lane * (3.8 + (index // 32) * 1.1)
        z = -15 + (index % 32) * 3.3
        # Native YDR reused from an earlier local Cyberpunk asset conversion.
        add(f"Supron mesh instance {index:03d}", x, 0.16, z,
            1.0, 0xB9BEC5, asset=MODEL)
    data = pack_listfile(records, record_versions={2: 2})
    if validate_nef8_scene(data) != len(records):
        raise RuntimeError("NEF8 scene integrity check failed")
    count.update(total_records=len(records), scene_bytes=len(data))
    return data, count

def file_hash(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()

def create() -> None:
    if DEST.exists():
        raise RuntimeError(f"Refusing to overwrite existing benchmark: {DEST}")
    if not (SOURCE / "assets" / MODEL).is_file():
        raise RuntimeError("Previously imported Cyberpunk model unavailable: " + MODEL)
    if not (SOURCE / "assets" / TEXTURE).is_file():
        raise RuntimeError("Previously imported Cyberpunk texture unavailable: " + TEXTURE)
    stage = DEST.with_name("_CyberpunkRendererBenchmark_staging")
    if stage.exists():
        raise RuntimeError("Staging directory already exists")
    try:
        (stage / "assets").mkdir(parents=True)
        for relative in (MODEL, TEXTURE):
            src = SOURCE / "assets" / relative
            dst = stage / "assets" / relative
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dst)
        for filename, amount in (("main.nscn", SAFE_CAR_COUNT),
                                  ("stress.nscn", STRESS_CAR_COUNT)):
            scene, _ = build_scene(amount)
            (stage / filename).write_bytes(scene)
        manifest = {
            "schema_version": "1", "engine": "NorthStarCpp",
            "name": "Cyberpunk Renderer Benchmark", "game_mode": "explore",
            "category": "Development", "template": "render-benchmark",
            "description": "Local deterministic street microbenchmark using an earlier converted Cyberpunk vehicle mesh",
            "tags": ["Renderer", "D3D12", "Vulkan", "Performance", "Private Assets"],
            "startup_scene": "main.nscn", "state": "local-qa",
            "asset_root": "assets",
            "providers": {"engine.render": "d3d12", "engine.physics": "jolt"},
        }
        (stage / "northstarcpp.project.json").write_text(
            json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        reference = {
            "schema": "northstar.benchmark.manifest.v1",
            "source_game": r"C:\Games\Cyberpunk 2077",
            "source_kind": "PREVIOUSLY_IMPORTED_GAME_ASSET_NOT_ORIGINAL_SECTOR",
            "target_sector": r"base\worlds\03_night_city\_compiled\default\exterior_-18_28_0_0.streamingsector",
            "sector_extraction_status": "NOT_EXTRACTED",
            "presets": {"main.nscn": build_scene(SAFE_CAR_COUNT)[1],
                        "stress.nscn": build_scene(STRESS_CAR_COUNT)[1]},
            "local_assets": {name: file_hash(stage / "assets" / name)
                             for name in (MODEL, TEXTURE)},
            "limitations": ["Synthetic street layout; not a Cyberpunk streamingsector.",
                            "Native conversions are for local tests only.",
                            "GPU timestamp support must be confirmed independently."],
        }
        (stage / "benchmark_manifest.json").write_text(
            json.dumps(reference, indent=2) + "\n", encoding="utf-8")
        (stage / ".gitignore").write_text(
            "*\n!.gitignore\n", encoding="utf-8")
        (stage / "run.cmd").write_text(
            '@echo off\r\nsetlocal\r\nfor %%I in ("%~dp0..\\..") do set "ROOT=%%~fI"\r\n'
            'if not defined NORTHSTARCPP_PLAYER_EXE set "NORTHSTARCPP_PLAYER_EXE=%ROOT%\\out\\build\\northstarcpp_player.exe"\r\n'
            'if not exist "%NORTHSTARCPP_PLAYER_EXE%" (echo Missing Player executable & exit /b 2)\r\n'
            'if not defined NORTHSTARCPP_RENDER_PROVIDER set "NORTHSTARCPP_RENDER_PROVIDER=d3d12"\r\n'
            'cd /d "%ROOT%"\r\n'
            '"%NORTHSTARCPP_PLAYER_EXE%" --scene "%~dp0main.nscn" --shared-assets "%ROOT%\\engine\\northstarcpp\\resources\\sharedAssets" --explore %*\r\n'
            'exit /b %ERRORLEVEL%\r\n', encoding="utf-8")
        (stage / "README.md").write_text(
            "# Cyberpunk Renderer Microbenchmark\n\n"
            "Local benchmark project for NorthStarCpp. **This is a synthetic 120 m street** using "
            "an authentic previously-converted Cyberpunk Mahir Supron YDR mesh, **not** an original "
            "Night City scene extraction. Do not publish the project or its game assets.\n\n"
            "Run `run.cmd` for a 16-car reference scene; use `--scene Projects/CyberpunkRendererBenchmark/stress.nscn` "
            "for 96 instances. Keep viewport resolution, camera, renderer version, driver, "
            "VSync and PostFX identical between comparisons. Perform warm-up before collecting "
            "1000 consecutive frames, record CPU frame p50/p95/p99, GPU time when timestamp "
            "queries are available, 1% low FPS, draw calls and VRAM residency. "
            "Do not substitute CPU frame time for GPU timestamps.\n\n"
            "For original sector reference extraction use `tools/extract_cp2077_sector.ps1`; "
            "that requires a separately installed WolvenKit CLI and does not turn a CR2W "
            "streamingsector directly into a NorthStar scene.\n",
            encoding="utf-8")
        stage.rename(DEST)
    except Exception:
        shutil.rmtree(stage, ignore_errors=True)
        raise

def verify() -> dict:
    if not DEST.is_dir():
        raise RuntimeError("Project not generated")
    manifest = json.loads((DEST / "benchmark_manifest.json").read_text("utf-8"))
    for scene, preset in (("main.nscn", SAFE_CAR_COUNT), ("stress.nscn", STRESS_CAR_COUNT)):
        actual = read_nef8_scene_records((DEST / scene).read_bytes())
        expected_count = build_scene(preset)[1]["total_records"]
        if len(actual) != expected_count:
            raise RuntimeError(f"Scene mismatch: {scene}: {len(actual)} != {expected_count}")
    for rel, expected in manifest["local_assets"].items():
        if file_hash(DEST / "assets" / rel) != expected:
            raise RuntimeError(f"Local resource SHA256 mismatch: {rel}")
    return {"status": "verified", "scenes": ["main.nscn", "stress.nscn"],
            "licensed_game_asset_count": len(manifest["local_assets"]),
            "extracted_world_sector": False}

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--verify", action="store_true")
    a = parser.parse_args()
    result = verify() if a.verify else (create() or verify())
    print(json.dumps(result, indent=2))
