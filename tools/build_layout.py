"""Canonical source/build/package layout for NorthStarCpp.

One CMake binary tree (out/build) serves Debug, Release and RelWithDebInfo.
Reconfigure the build type before building; do not build types concurrently.
"""
from contextlib import contextmanager
import os
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE_ROOT = ROOT / "engine" / "northstarcpp" / "modules"
OUTPUT_ROOT = ROOT / "out"
BUILD_DIR = OUTPUT_ROOT / "build"
LOG_DIR = OUTPUT_ROOT / "logs"
QA_DIR = OUTPUT_ROOT / "qa"
PACKAGE_DIR = OUTPUT_ROOT / "package"
QA_PACKAGE_DIR = PACKAGE_DIR / "qa"
RELEASE_PACKAGE_DIR = PACKAGE_DIR / "release"
GAME_PACKAGE_DIR = PACKAGE_DIR / "games"

def canonical_build_path(kind="Release"):
    if kind not in ("Debug", "Release", "RelWithDebInfo"):
        raise ValueError("Unsupported build type: " + str(kind))
    return BUILD_DIR

def require_canonical_build(path):
    candidate = Path(path).resolve()
    if candidate != BUILD_DIR.resolve():
        raise ValueError("Only one NorthStarCpp CMake build tree is supported: "
                         + str(BUILD_DIR) + " (requested " + str(candidate) + ")")
    return candidate

def require_inside_output(path, purpose="Output"):
    candidate = Path(path).resolve()
    if OUTPUT_ROOT.resolve() not in candidate.parents:
        raise ValueError(purpose + " must be inside " + str(OUTPUT_ROOT) +
                         ": " + str(candidate))
    return candidate

def configured_build_type(path=BUILD_DIR):
    cache = Path(path) / "CMakeCache.txt"
    if not cache.is_file():
        return None
    for line in cache.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith("CMAKE_BUILD_TYPE:STRING="):
            return line.partition("=")[2]
    return None


@contextmanager
def build_tree_lock(path, *, dry_run=False):
    """Serialize the configure, Ninja and packaging operations for one tree."""
    if dry_run:
        yield
        return
    path = Path(path).resolve()
    path.parent.mkdir(parents=True, exist_ok=True)
    lock = path.with_name(path.name + ".lock")
    # Keep the lock outside the tree so clean --purge cannot unlink it.
    # Ownership belongs to the open file handle and ends on process exit.
    with lock.open("a+b") as handle:
        try:
            if os.name == "nt":
                import msvcrt
                handle.seek(0)
                msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(handle.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as exc:
            raise OSError(f"NorthStar build tree is busy: {path}") from exc
        yield
