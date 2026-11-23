"""Convert extracted local GTA V weather samples into NorthStar NAC assets.

Input: out/weather_audio_import/wav, decoded by convert_gtav_weather_banks.py.
Output: engine/northstarcpp/resources/sharedAssets/audio/weather/*.nac
        and an index of clips. No GTA keys or raw WAVs enter sharedAssets.

These local-only assets contain third-party game audio. Never commit or ship
them without appropriate rights.
"""
from __future__ import annotations

import hashlib
import json
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "out/weather_audio_import/wav"
REPORT = ROOT / "out/weather_audio_import/decode_report.json"
STAGE = ROOT / "out/weather_audio_import/nac_stage"
DEST = ROOT / "engine/northstarcpp/resources/sharedAssets/audio/weather"
PACKER = ROOT / "out/build/northstarcpp_nac_pack.exe"

EXPECTED = {"weather": 70, "thunder": 3, "lightning": 10}


def main() -> int:
    if not PACKER.is_file() or not REPORT.is_file():
        raise RuntimeError("Build northstarcpp_nac_pack and decode all GTA V weather banks first")
    report = json.loads(REPORT.read_text(encoding="utf-8"))
    grouped: dict[str, list[dict]] = {name: [] for name in EXPECTED}
    for bank in report:
        if not bank["success"]:
            raise RuntimeError(f"Source bank decode was not successful: {bank['awc']}")
        name = bank["awc"].removesuffix(".awc")
        if name == "weather":
            group = "weather"
        elif name.startswith("thunder_roll_"):
            group = "thunder"
        elif name.startswith("lightning_strike_"):
            group = "lightning"
        else:
            raise RuntimeError(f"Unexpected imported source bank: {bank['awc']}")
        for index, sample in enumerate(bank["samples"], 1):
            src = SOURCE / name / sample["file"]
            if not src.is_file():
                raise FileNotFoundError(src)
            if group == "weather":
                # Source IDs are hashes; individual rain/wind classification
                # requires validated GTA audio metadata, not guessing.
                clip = "weather_" + src.stem.removeprefix("hash_").lower()
            elif group == "thunder":
                clip = name
            else:
                clip = f"{name}_{index:02d}"
            if len(clip) > 47 or not clip.replace("_", "").isalnum():
                raise RuntimeError("Invalid NAC clip identifier: " + clip)
            grouped[group].append({
                "id": clip,
                "source_bank": bank["awc"],
                "source_stream": src.stem,
                "source_file": src,
                "seconds": sample["duration_seconds"],
                "hz": sample["sample_rate"],
            })
    for group, count in EXPECTED.items():
        if len(grouped[group]) != count:
            raise RuntimeError(f"{group}: expected {count} clips, got {len(grouped[group])}")
        ids = [entry["id"] for entry in grouped[group]]
        if len(set(ids)) != len(ids):
            raise RuntimeError(f"Duplicate identifiers in {group}")

    DEST.mkdir(parents=True, exist_ok=True)
    catalog = {
        "format": "NorthStar NEF8/NAC",
        "source": "User's local Grand Theft Auto V installation",
        "license": "Third-party game audio; local testing only. Not cleared for public redistribution.",
        "groups": {},
    }
    for group, clips in grouped.items():
        stage = STAGE / group
        stage.mkdir(parents=True, exist_ok=True)
        for sample in clips:
            dest_wav = stage / (sample["id"] + ".wav")
            if dest_wav.exists():
                dest_wav.unlink()
            shutil.copyfile(sample["source_file"], dest_wav)
        nac_file = DEST / (group + ".nac")
        if nac_file.exists():
            raise RuntimeError(f"Refusing to overwrite existing asset: {nac_file}")
        pack = subprocess.run([str(PACKER), "pack", str(stage), str(nac_file)],
                              capture_output=True, text=True, timeout=80)
        if pack.returncode:
            raise RuntimeError(f"NAC {group} pack failed:\n{pack.stdout}\n{pack.stderr}")
        verify = subprocess.run([str(PACKER), "verify", str(nac_file)],
                                capture_output=True, text=True, timeout=30)
        if verify.returncode or f"tracks={len(clips)} " not in verify.stdout:
            raise RuntimeError(f"NAC {group} verification failed:\n{verify.stdout}\n{verify.stderr}")
        catalog["groups"][group] = {
            "asset": f"audio/weather/{group}.nac",
            "tracks": [
                {k: v for k, v in item.items() if k != "source_file"}
                for item in clips
            ],
            "sha256": hashlib.sha256(nac_file.read_bytes()).hexdigest(),
            "bytes": nac_file.stat().st_size,
        }
        print(pack.stdout.strip())
        print(verify.stdout.strip())
    (DEST / "catalog.json").write_text(
        json.dumps(catalog, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"Total: {sum(len(grouped[group]) for group in EXPECTED)} verified streams in {len(EXPECTED)} NAC assets")
    print("Asset directory:", DEST)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
