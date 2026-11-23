"""Regression for separately authored pickup collision and native visual size.

Scene V3 uses 'size' for the Jolt broadphase body and 'scale' for rendering.
The shared pistol's original mesh size was 1.0; restoring a 1.0-metre
physics cube would make an oversized collider. Confirm the two stay decoupled.
"""
from pathlib import Path
import math
import shlex

ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / "engine" / "northstarcpp" / "resources" / "sharedAssets"
PREFAB = ASSETS / "prefabs" / "weapon" / "pistol.nprefab"


def check() -> None:
    records = [shlex.split(line) for line in PREFAB.read_text(encoding="utf-8").splitlines()
               if line.startswith("entity ")]
    assert len(records) == 1, "Pistol prefab must have exactly one world body"
    obj = records[0]
    assert obj[3] == "Pistol"
    assert obj[7] == "models/weapon/pistol/pistol.ydd"
    assert (ASSETS / obj[7]).is_file(), "The visible pistol mesh must exist"
    body_size = float(obj[11])
    physical_mass = float(obj[14])
    visual_scales = tuple(map(float, obj[18:21]))
    assert math.isclose(physical_mass, 0.65, abs_tol=1e-6)
    assert math.isclose(body_size, 0.30, abs_tol=1e-6)
    assert obj[23] == "1" and obj[24] == "1", "Visibility and collision are required"
    for component in visual_scales:
        assert math.isclose(body_size * component, 1.0, rel_tol=0, abs_tol=1e-5), (
            f"Rendered pistol dimension must match the original size 1.0, got "
            f"{body_size * component}"
        )
    print("PASS full-size pistol visual (1.00), 0.30-m collider, 0.65-kg Jolt body")


if __name__ == "__main__":
    check()
