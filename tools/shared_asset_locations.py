"""Canonical paths for NorthStarCpp shared runtime and editable source assets.

The runtime VFS is always under engine/.../sharedAssets; raw imported sources
reside outside the runtime mount in the workspace's Shared/Source area.
"""
from pathlib import Path

REPOSITORY = Path(__file__).resolve().parents[1]
WORKSPACE = REPOSITORY.parent
RUNTIME = REPOSITORY / "engine/northstarcpp/resources/sharedAssets"
SOURCE = WORKSPACE / "Shared/Source/NorthStarCpp"
CHARACTER_SOURCES = SOURCE / "characters"
ELLIE_SOURCE = CHARACTER_SOURCES / "ellie"
ISAAC_SOURCE = CHARACTER_SOURCES / "isaac"
SKY_SOURCE = SOURCE / "environment/sky"
