#!/usr/bin/env python3
"""Extract native TLOU2R ANIM streaming companions read-only from local PSARC.

Source streams remain private under out/tlou2_native. Does not decode ICE.
"""
from __future__ import annotations
import hashlib
import json
from pathlib import Path
from tools.dev.tlou2_psarc_local import DSAR,PSAR
ROOT=Path(__file__).resolve().parents[2]
SOURCE=Path(r"C:\Games\The Last of Us Part II Remastered\build\pc\main\world-forward-base.psarc")
DLL=Path(r"C:\msys64\mingw64\bin\liblz4.dll")
DEST=ROOT/"out/tlou2_native/extracted/world-forward-base/streams"

def main():
    source=DSAR(SOURCE,DLL)
    try:
        index=PSAR(source)
        paths=sorted(p for p in index.names if
            p.startswith("animstream97/anim-fob-finding-isaac.") and p.endswith(".stm"))
        if len(paths)!=4:raise ValueError(f"Expected four identified stream files, got {len(paths)}")
        entries=[]
        for path in paths:
            blob=index.read_entry(index.names_map[path],max_size=16*1024*1024)
            target=DEST/Path(path).name
            target.parent.mkdir(parents=True,exist_ok=True)
            if target.exists():
                if target.read_bytes()!=blob:raise FileExistsError(target)
                action="VERIFIED"
            else:
                temp=target.with_suffix(".stm.partial")
                try:
                    temp.write_bytes(blob)
                    if temp.read_bytes()!=blob:raise IOError("Stream extraction mismatch")
                    temp.replace(target)
                finally:
                    if temp.exists():temp.unlink()
                action="EXTRACTED"
            record={"source_archive":str(SOURCE),"entry":path,
                    "file":str(target),"bytes":len(blob),
                    "sha256":hashlib.sha256(blob).hexdigest()}
            entries.append(record)
            print(action,path,len(blob),flush=True)
        manifest=DEST/"manifest.json"
        manifest.write_text(json.dumps({"schema":"northstar.tlou2r.original_anim_streams.v1",
            "status":"original_STM_no_ICE_decode_or_YCD", "streams":entries},
            indent=2),encoding="utf8")
        print("MANIFEST",manifest)
    finally: source.close()

if __name__=="__main__":main()
