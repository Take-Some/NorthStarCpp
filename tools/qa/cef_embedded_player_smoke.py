#!/usr/bin/env python3
"""QA-only real cross-process HWND parent for CEF GPU Player/PIE runtime.
No synthetic input. Runs in a disposable QA scene and never affects Qt docks.
"""
import argparse
import ctypes
import os
from pathlib import Path
import subprocess
import time
from ctypes import wintypes as w


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--scene", type=Path, required=True)
    parser.add_argument("--provider", choices=["d3d12", "vulkan"], default="d3d12")
    parser.add_argument("--timeout", type=int, default=65)
    opts = parser.parse_args()
    root = opts.root.resolve()
    scene = opts.scene.resolve()
    user32 = ctypes.WinDLL("user32", use_last_error=True)
    user32.CreateWindowExW.argtypes = [
        w.DWORD, w.LPCWSTR, w.LPCWSTR, w.DWORD,
        ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
        w.HWND, w.HMENU, w.HINSTANCE, w.LPVOID,
    ]
    user32.CreateWindowExW.restype = w.HWND
    parent = user32.CreateWindowExW(
        0, "STATIC", "NorthStar CEF embedded QA host",
        0x00CF0000, 60, 60, 1024, 700, None, None, None, None,
    )
    if not parent:
        raise OSError(ctypes.get_last_error(), "Cannot create QA HWND")
    user32.ShowWindow(parent, 8)  # SW_SHOWNA, do not activate the window.
    environment = os.environ.copy()
    environment.update(
        NORTHSTARCPP_UI_PROVIDER="cef",
        NORTHSTARCPP_UI_PLUGIN=str(root / "out/cef-gcc/cef_runtime/ui_cef.dll"),
        NORTHSTARCPP_CEF_ALLOW_UNSANDBOXED_PREVIEW="1",
        NORTHSTARCPP_RENDER_PROVIDER=opts.provider,
        NORTHSTARCPP_PROFILE_FRAMES="1000",
        NORTHSTARCPP_PROFILE_AUTOSTOP="1",
        NO_COLOR="1",
    )
    exe = root / "out/build/northstarcpp_player_cef_qa.exe"
    args = [str(exe), "--embed-parent", str(int(parent)),
            "--scene", str(scene),
            "--shared-assets", str(root / "engine/northstarcpp/resources/sharedAssets")]
    log = scene.parent / ("qa_embedded_" + opts.provider + ".log")
    try:
        with log.open("wb") as output:
            child = subprocess.Popen(
                args, cwd=root / "out/build", env=environment,
                stdin=subprocess.DEVNULL, stdout=output, stderr=subprocess.STDOUT,
            )
            messages = ctypes.create_string_buffer(80)
            end = time.monotonic() + opts.timeout
            while child.poll() is None and time.monotonic() < end:
                while user32.PeekMessageW(ctypes.byref(messages), None, 0, 0, 1):
                    user32.TranslateMessage(ctypes.byref(messages))
                    user32.DispatchMessageW(ctypes.byref(messages))
                time.sleep(0.012)
            if child.poll() is None:
                print("Embedded QA timed out; stopping QA child only", flush=True)
                child.terminate()
                try:
                    child.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    child.kill()
                    child.wait(timeout=5)
            result = child.returncode
    finally:
        user32.DestroyWindow(parent)
    lines = log.read_text("utf-8", errors="replace").splitlines()
    print("Embedded QA", opts.provider, "exit", result, "log", log, flush=True)
    for line in lines:
        if any(tag in line for tag in ("CEF-PLAYER-QA", "[ERROR]", "[FATAL]", "frame_profile")):
            print(line[:540], flush=True)
    return 0 if result == 0 and any(
        "HTML form mounted captureInput=true" in line for line in lines
    ) and any("northstarcpp.frame_profile" in line for line in lines) else 1


if __name__ == "__main__":
    raise SystemExit(main())
