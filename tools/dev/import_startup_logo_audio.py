#!/usr/bin/env python3
"""Convert the user-authored boot/logo.mp3 to the native NorthStar NAC format.

The original MP3 remains untouched. Offline FFmpeg decoding into PCM16 at
48 kHz stereo and the NorthStar NAC packer produce boot/logo.nac. The player
schedules this native asset through its engine.audio provider, not a separate
MP3 or OS playback path.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import sys
import subprocess
from pathlib import Path
import wave

ROOT = Path(__file__).resolve().parents[2]
BOOT = ROOT / "engine/northstarcpp/resources/sharedAssets/boot"
SOURCE = BOOT / "logo.mp3"
DESTINATION = BOOT / "logo.nac"
WAV_DIR = ROOT / "out/build/boot_logo_audio"
WAV_FILE = WAV_DIR / "logo.wav"
STAGED_NAC = ROOT / "out/build/boot_logo_audio/logo_staged.nac"
PACKER = ROOT / "out/build/northstarcpp_nac_pack.exe"
DEFAULT_FFMPEG = ROOT.parent / "Tools/toolbelt/third_party/ffmpeg/bin/ffmpeg.exe"

def file_sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()

def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ffmpeg", type=Path,
                        default=DEFAULT_FFMPEG if DEFAULT_FFMPEG.is_file() else
                        Path(shutil.which("ffmpeg") or "ffmpeg"))
    parser.add_argument("--verify-only", action="store_true")
    opts = parser.parse_args()
    if not SOURCE.is_file():
        parser.error(f"Missing authored boot soundtrack: {SOURCE}")
    if not PACKER.is_file():
        parser.error(f"Native NAC Packer not built: {PACKER}")
    if not opts.verify_only:
        ffmpeg = str(opts.ffmpeg)
        WAV_DIR.mkdir(parents=True, exist_ok=True)
        subprocess.run([ffmpeg, "-hide_banner", "-nostdin", "-loglevel", "error",
                        "-y", "-i", str(SOURCE), "-map", "0:a:0",
                        "-ar", "48000", "-ac", "2", "-c:a", "pcm_s16le",
                        str(WAV_FILE)], check=True)
        with wave.open(str(WAV_FILE), "rb") as wav:
            seconds = wav.getnframes() / wav.getframerate()
            if wav.getnchannels()!=2 or wav.getsampwidth()!=2 or not 12 <= seconds < 12.2:
                raise ValueError("Unexpected logo.mp3 PCM format or duration")
        STAGED_NAC.unlink(missing_ok=True)
        subprocess.run([str(PACKER), "pack", str(WAV_DIR), str(STAGED_NAC)],
                       check=True)
        subprocess.run([str(PACKER), "verify", str(STAGED_NAC)], check=True)
        STAGED_NAC.replace(DESTINATION)
    subprocess.run([str(PACKER), "verify", str(DESTINATION)], check=True)
    # The same decoded PCM supplies two *separate* products: actual NAC voice
    # data and deterministic animation metadata. No arbitrary editor keyframes.
    subprocess.run([sys.executable,
        str(ROOT/"tools/dev/analyze_startup_logo_audio.py"),
        *(["--verify-only"] if opts.verify_only else [])],check=True)
    # FNV1a ID used by the native packer's one-track "logo" dictionary.
    track_id=2166136261
    for c in b"logo":
        track_id=((track_id^c)*16777619)&0xffffffff
    print(json.dumps({
        "original_mp3":str(SOURCE),
        "original_sha256":file_sha256(SOURCE),
        "native_nac":str(DESTINATION),
        "native_sha256":file_sha256(DESTINATION),
        "track_id":track_id,
        "note":"logo.mp3 is unchanged; waveform is the only startup soundtrack"
    },ensure_ascii=False,indent=2))

if __name__=="__main__":
    main()
