#!/usr/bin/env python3
"""Select and verify original Ellie gameplay animation PAKs in local TLOU2R.

Files stay under out/tlou2_native (private build output), never in public
sharedAssets. Source PSARC is opened read-only; no DRM bypass or ICE decoding.
"""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
from tools.dev.tlou2_psarc_local import DSAR, PSAR

ROOT=Path(__file__).resolve().parents[2]
GAME=Path(r"C:\Games\The Last of Us Part II Remastered")
PACKAGES=(
    "anim-ellie-player-mm-explore.pak",
    "anim-ellie-player-movement.pak",
    "anim-ellie-player-traversal.pak",
    "anim-ellie-player-mm-aim.pak",
)

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--game",type=Path,default=GAME)
    p.add_argument("--output",type=Path,default=ROOT/"out/tlou2_native/extracted")
    p.add_argument("--package",action="append",help="Exact anim-*.pak filename; repeat")
    p.add_argument("--liblz4",type=Path,default=Path(r"C:\msys64\mingw64\bin\liblz4.dll"))
    a=p.parse_args()
    names=tuple(a.package or PACKAGES)
    if len(set(names))!=len(names) or any("/" in n or "\\" in n or
         not n.startswith("anim-") or not n.endswith(".pak") for n in names):
        p.error("Specify distinct safe native animation PAK filenames")
    archive=a.game/"build/pc/main/sp-common.psarc"
    dsar=DSAR(archive,a.liblz4)
    result=[]
    try:
        index=PSAR(dsar)
        for name in names:
            source="actor97/"+name
            if source not in index.names_map:
                print("MISSING",source,flush=True)
                continue
            entry=index.names_map[source]
            blob=index.read_entry(entry,max_size=128*1024*1024)
            if len(blob)<128 or int.from_bytes(blob[:4],"little") not in (2681,2685):
                raise ValueError("Not native PAK "+source)
            target=a.output/"sp-common"/name
            target.parent.mkdir(parents=True,exist_ok=True)
            if target.exists():
                if target.read_bytes()!=blob:
                    raise FileExistsError("Refuse to replace changed PAK: "+str(target))
                state="VERIFIED"
            else:
                tmp=target.with_suffix(".pak.partial")
                try:
                    tmp.write_bytes(blob)
                    if tmp.read_bytes()!=blob:
                        raise IOError("Extracted file mismatch")
                    tmp.replace(target)
                finally:
                    if tmp.exists():tmp.unlink()
                state="EXTRACTED"
            entry={"source_archive":str(archive),"source_entry":source,
                    "output":str(target),"bytes":len(blob),
                    "sha256":hashlib.sha256(blob).hexdigest(),"status":state}
            result.append(entry)
            print(state,name,len(blob),entry["sha256"][:16],flush=True)
        manifest=a.output/"sp-common"/"native_animation_sources.json"
        manifest.write_text(json.dumps({"status":"Original PAK resources, NOT YCD",
                           "packages":result},indent=2),encoding="utf-8")
        print("MANIFEST",manifest,flush=True)
        return 0 if len(result)==len(names) else 3
    finally:
        dsar.close()

if __name__=="__main__":
    raise SystemExit(main())
