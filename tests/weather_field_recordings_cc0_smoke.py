#!/usr/bin/env python3
"""Provenance/format smoke test for locally acquired CC0 weather field recordings."""
from __future__ import annotations
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import wave

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT.parent
SOURCES = BASE / "Tools" / "tmp" / "weather_field_recordings_20261123"
WEATHER = ROOT / "engine" / "northstarcpp" / "resources" / "sharedAssets" / "audio" / "weather"
BANK = WEATHER / "field_recordings_cc0.nac"
MANIFEST = WEATHER / "field_recordings_cc0.catalog.json"
PACKER = BASE / "Tools" / "northstar-nac-packer.exe"

def require(ok: bool, detail: str) -> None:
    if not ok:
        raise RuntimeError(detail)

def main() -> int:
    data = json.loads(MANIFEST.read_text(encoding="utf-8"))
    require(data["bank"] == "audio/weather/field_recordings_cc0.nac","Wrong VFS asset")
    require(data["captured_nature"] is True and data["generated_audio"] is False,
            "Source audio must not be synthetic")
    require("CC0" in data["source_license"], "Expected verified CC0 license")
    tracks = data["tracks"]
    require(len(tracks) == 6, "Unexpected number of field recordings")
    names = []
    for track in tracks:
        name = track["id"]
        require(name not in names and re.fullmatch(r"[a-z0-9_]{1,47}", name),
                "Duplicate or illegal NAC track identifier")
        names.append(name)
        require(track["source_page"].startswith("https://bigsoundbank.com/"),
                "Unknown provenance page")
        require(track["emitter_condition"], "No source-bound event definition")
        raw = SOURCES / (name + ".wav")
        require(raw.is_file(),f"Original field recording missing: {raw}")
        require(hashlib.sha256(raw.read_bytes()).hexdigest() ==
                track["sha256_original_wav"],f"Original WAV changed: {name}")
        with wave.open(str(raw),"rb") as w:
            require(w.getframerate()==track["sample_rate"],"Sample rate mismatch")
            require(w.getnchannels()==track["channels"],"Channel layout mismatch")
            require(w.getsampwidth()*8==track["bits"],"Bit depth mismatch")
            require(abs(w.getnframes()/w.getframerate()-track["duration_s"])<.01,
                    "Duration mismatch")
    require(PACKER.is_file(),"Native NAC packer missing")
    for verb in ["verify","inspect"]:
        run=subprocess.run([str(PACKER),verb,"--input",str(BANK)],
                           capture_output=True,text=True,timeout=45)
        require(run.returncode==0,f"{verb} failed: {run.stdout}\n{run.stderr}")
        require("entries=6" in run.stdout,f"{verb} did not validate six tracks")
        if verb=="inspect":
            reported=re.findall(r"^track ([a-z0-9_]+) ",run.stdout,re.MULTILINE)
            require(sorted(reported)==sorted(names),
                    "Native NAC track list differs from provenance manifest")
    print("PASS weather field recordings CC0: 6 original WAV hashes, metadata, NAC verified")
    return 0

if __name__=="__main__":
    try:sys.exit(main())
    except Exception as exc:
        print(f"FAIL weather field recordings CC0: {exc}",file=sys.stderr)
        sys.exit(1)
