#!/usr/bin/env python3
"""Source-backed female NPC hair texture setup, reproducible offline.

Hair source and material are extracted from the user's installed game archives.
This converts the sampled root-to-tip hair profile into an RGBA albedo with
the original Strand_Alpha transparency texture. Exact REDengine hair shading
and simulated strands are NOT yet supported; keep originals for future parity.
"""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import shutil
import subprocess

ROOT=Path(__file__).resolve().parents[2]
VAR=ROOT/"engine/northstarcpp/resources/sharedAssets/characters/humanoid/variants/female_urban_01"
TARGET=VAR/"source/hair"
STAGING=ROOT.parent/"TMP/Red4Hair"
RAW=STAGING/"raw"
PROFILE=STAGING/"base/characters/common/hair/textures/hair_profiles"
MAPS=STAGING/"base/characters/common/hair/textures"
MAGICK=ROOT.parent/"Tools/toolbelt/third_party/imagemagick/bin/magick.exe"
ORIGIN="base/characters/common/hair/hh_043_wa__modern_bob/hh_043_wa__modern_bob.mesh"

FILES={
    "modern_bob.glb":RAW/"hh_043_wa__modern_bob.glb",
    "modern_bob.mesh":STAGING/"hh_043_wa__modern_bob.mesh",
    "black_carbon.hp":PROFILE/"black_carbon.hp",
    "black_carbon.hp.json":STAGING/"black_carbon.hp.json",
    "black_carbon__long.mi":PROFILE/"black_carbon__long.mi",
    "master__long.mi":PROFILE/"_master__long.mi",
    "strand_alpha.png":RAW/"hh_long01_alpha01_r.png",
    "strand_gradient.png":RAW/"hh_long01_grad01_r.png",
    "strand_id.png":RAW/"hh_long01_id01_r.png",
    "strand_flow.png":RAW/"hh_long01_flow01_d.png",
}

def digest(path:Path)->str:
    return hashlib.sha256(path.read_bytes()).hexdigest()

def color_lut():
    doc=json.loads((TARGET/"black_carbon.hp.json").read_text(encoding="utf-8-sig"))
    entries=doc["Data"]["RootChunk"]["gradientEntriesRootToTip"]
    points=sorted((float(e["value"]),
        tuple(int(e["color"][k]) for k in ("Red","Green","Blue")))
        for e in entries)
    assert len(points)>=2 and all(0<=t<=1 for t,_ in points)
    data=bytearray()
    for i in range(256):
        t=i/255.
        lo,hi=points[0],points[-1]
        if t<=points[0][0]:
            data.extend(bytes(points[0][1]));continue
        if t>=points[-1][0]:
            data.extend(bytes(points[-1][1]));continue
        for a,b in zip(points,points[1:]):
            if a[0]<=t<=b[0]:
                lo,hi=a,b;break
        w=(t-lo[0])/(hi[0]-lo[0])
        data.extend(bytes(round(lo[1][c]*(1-w)+hi[1][c]*w) for c in range(3)))
    lut=TARGET/"hair_profile_lut.ppm"
    lut.write_bytes(b"P6\n256 1\n255\n"+data)
    return lut

def prepare():
    TARGET.mkdir(parents=True,exist_ok=True)
    for dest,src in FILES.items():
        if not src.is_file():
            raise FileNotFoundError(src)
        shutil.copy2(src,TARGET/dest)
    lut=color_lut()
    profile=TARGET/"strand_gradient.png"
    alpha=TARGET/"strand_alpha.png"
    color=TARGET/"hair_rgb.png"
    albedo=TARGET/"hair_albedo.png"
    subprocess.run([str(MAGICK),str(profile),"-resize","1024x1024!",
                    str(lut),"-clut","-define","png:color-type=2",str(color)],
                   check=True,timeout=90)
    subprocess.run([str(MAGICK),str(color),str(alpha),"-alpha","off",
                    "-compose","CopyOpacity","-composite",
                    "-define","png:color-type=6",str(albedo)],
                   check=True,timeout=90)
    blob=albedo.read_bytes()
    assert blob[:8]==bytes.fromhex("89504e470d0a1a0a")
    assert blob[25]==6,blob[25]
    report={
        "schema":"northstar.hair.material-import.v1",
        "hairSource":ORIGIN,
        "hairSourceSha256":digest(TARGET/"modern_bob.glb"),
        "materialProfile":"black_carbon",
        "profileSource":"base/characters/common/hair/textures/hair_profiles/black_carbon.hp",
        "baseMaterial":"base/materials/hair.mt",
        "sourceTextures":{
            "alpha":"base/characters/common/hair/textures/hh_long01_alpha01_r.xbm",
            "gradient":"base/characters/common/hair/textures/hh_long01_grad01_r.xbm",
            "strandId":"base/characters/common/hair/textures/hh_long01_id01_r.xbm",
            "flow":"base/characters/common/hair/textures/hh_long01_flow01_d.xbm"
        },
        "derivedBaseColor":str(albedo.relative_to(VAR)),
        "derivedBaseColorSha256":digest(albedo),
        "render":"native PBR masked cutout using original alpha and sampled original profile gradient",
        "exactREDengineShaderParity":False,
        "strandDynamicJointRetargeting":"pending",
        "gpuVisualVerified":False
    }
    (TARGET/"hair_material_source.json").write_text(
        json.dumps(report,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
    print(json.dumps({"hair_png":str(albedo),"size":albedo.stat().st_size,
        "profile":"black_carbon","source_geometry":str(TARGET/"modern_bob.glb"),
        "source_sha256":report["hairSourceSha256"]},ensure_ascii=False))

if __name__=="__main__":prepare()
