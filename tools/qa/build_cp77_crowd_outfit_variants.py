#!/usr/bin/env python3
"""Build four source-backed CP2077 crowd clothing / hair-color variants for NorthStar.

Converts authored RED4 skinned GLB body + head, reuses the already-verified
native 71-joint female rig and an original RED4 skinned modern-bob hair mesh.
The existing high-definition female_urban_01 remains unchanged.

Game and imported source files are read only. Reimport output remains local;
do not redistribute copyrighted source-derived assets without permission.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa import assemble_female_urban_npc as build

# Keep import independent from a particular game project's directory.
# Project migrations may move extracted source GLBs to private TMP storage.
SOURCE_CANDIDATES = (
    ROOT.parent / ("Projects/KaylaNightCity/migration/source-assets/"
                   "models/characters/cyberpunk/crowd"),
    ROOT.parent / ("TMP/Projects/KaylaNightCity/assets/"
                   "models/characters/cyberpunk/crowd"),
    ROOT.parent / ("TMP/Projects/KaylaNightCity/.newviso/cache/"
                   "cp_npcs/variants_glb"),
)
GAME_SOURCE = next((folder for folder in SOURCE_CANDIDATES if
    all((folder/("crowd__districts_wa_"+n+".glb")).is_file()
        for n in ("casual_02","corporate_01","dirty_01","punk_01"))),
    SOURCE_CANDIDATES[0])
SHARED = ROOT / "engine/northstarcpp/resources/sharedAssets"
PREFAB_BASE = SHARED / "prefabs/characters/female_urban_01.nprefab"
STAGE = ROOT / "out/qa/cp77_npc_appearance_variants"
MAGICK = ROOT.parent / "Tools/toolbelt/third_party/imagemagick/bin/magick.exe"
RIG = SHARED / "characters/humanoid/skeletons/female_base.ymt"
CLIPS = ("characters/humanoid/variants/female_urban_01/animations/animations.xml")
MODEL_BASE = "characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd"

# The hair source mesh remains modern_bob in all four variants. Colorization
# retains the real source texture's strand detail; hairstyle diversity is a
# separate future extraction requirement, NOT claimed as complete here.
VARIANTS = (
    ("female_casual_02", "casual_02", "warm_brown", "#996a44"),
    ("female_corporate_01", "corporate_01", "dark_chestnut", "#4c362d"),
    ("female_streetworn_01", "dirty_01", "ash_blonde", "#b2a083"),
    ("female_punk_01", "punk_01", "burgundy", "#773746"),
)


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def copy_verified(src: Path, dst: Path):
    dst.parent.mkdir(parents=True,exist_ok=True)
    if dst.exists():
        if sha256(src)!=sha256(dst):
            raise FileExistsError("Existing native resource differs: "+str(dst))
        return "VERIFIED"
    temp=dst.with_name(dst.name+".northstar.partial")
    if temp.exists():
        raise FileExistsError("Incomplete prior import: "+str(temp))
    try:
        shutil.copy2(src,temp)
        if sha256(temp)!=sha256(src):
            raise IOError("Asset source copy checksum mismatch: "+str(dst))
        temp.replace(dst)
    finally:
        if temp.exists(): temp.unlink()
    return "CREATED"


def tint_hair(source:Path, target:Path, color:str):
    if not source.exists() or not MAGICK.is_file():
        raise FileNotFoundError("Original hair texture or local ImageMagick missing")
    target.parent.mkdir(parents=True,exist_ok=True)
    if target.exists():return
    subprocess.run([str(MAGICK),str(source),"-colorspace","gray",
                    "-auto-level","-fill",color,"-colorize","48%",
                    str(target)],check=True,timeout=45)
    if not target.is_file() or target.stat().st_size<2048:
        raise ValueError("Hair color variant conversion failed")
    

def prefab_for_variant(variant_id:str,prefix:str)->str:
    source=PREFAB_BASE.read_text("utf8")
    if not source.startswith("NorthStarCpp.Scene 3"):
        raise ValueError("Unrecognized NorthStar Scene prefab")
    if source.count(MODEL_BASE)!=1:
        raise ValueError("Prefab no longer references canonical source mesh once")
    asset=prefix+"/models/"+variant_id+".ydd"
    result=source.replace(MODEL_BASE,asset)
    # Keep native YCD reference from the already working prefab; same rig.
    result=result.replace('scene "Female Urban 01"','scene "'+variant_id+'"',1)
    result=result.replace('"Female Urban 01" "Default"', '"'+variant_id+'" "Default"',1)
    return result


def build_one(variant_id,variant_source,hair_profile,hair_color):
    source=GAME_SOURCE/("crowd__districts_wa_"+variant_source+".glb")
    if not source.is_file() or not RIG.is_file():
        raise FileNotFoundError("Missing native source or common rig: "+str(source))
    prefix="characters/humanoid/variants/"+variant_id
    stage=STAGE/variant_id
    target=SHARED/prefix
    build.PREFIX=prefix
    build.VAR=target
    build.MODEL_ID=variant_id
    build.SOURCE=source
    build.STAGE=stage
    build.MATERIAL_PREFIX=prefix+"/materials/appearance.ymat@"
    build.TEXTURE_PREFIX=prefix+"/textures/appearance.ytd@"
    original_hair=SHARED/("characters/humanoid/variants/female_urban_01/"
                          "source/hair/hair_albedo.png")
    hair_tinted=stage/("hair_"+hair_profile+".png")
    tint_hair(original_hair,hair_tinted,hair_color)
    build.HAIR_ALBEDO=hair_tinted
    data,sections,sources=build.build_model()
    report=build.stage(data,sections,sources)
    # The engine's native skinned-YDD loader intentionally requires an
    # adjacent <model>.skeleton.ymt. A profile-level rig path alone does
    # NOT enable skinning. Install the exact canonical bind-pose YMT beside
    # each model, preserving shared hierarchy and authored YCD compatibility.
    companion=target/("models/"+variant_id+".skeleton.ymt")
    source_rig=SHARED/("characters/humanoid/variants/female_urban_01/"
                      "models/female_urban_01.skeleton.ymt")
    if not source_rig.is_file():
        raise FileNotFoundError("Canonical skinned YMT companion missing: "+str(source_rig))
    artifacts=(
        (stage/(variant_id+".ydd"),target/("models/"+variant_id+".ydd")),
        (source_rig,companion),
        (stage/"appearance.ymat",target/"materials/appearance.ymat"),
        (stage/"appearance.ymat.xml",target/"materials/appearance.ymat.xml"),
        (stage/"appearance.ytd",target/"textures/appearance.ytd"),
    )
    statuses=[]
    for src,dest in artifacts:
        statuses.append({"name":str(dest.relative_to(SHARED)),
                         "status":copy_verified(src,dest),"bytes":dest.stat().st_size,
                         "sha256":sha256(dest)})
    # A dedicated prefab allows each NPC to have its own genuinely different
    # geometry, rather than just a recolored material on the same base model.
    prefab=SHARED/"prefabs/characters"/(variant_id+".nprefab")
    raw=prefab_for_variant(variant_id,prefix).encode("utf8")
    authored=stage/(variant_id+".nprefab")
    authored.write_bytes(raw)
    statuses.append({"name":str(prefab.relative_to(SHARED)),
                     "status":copy_verified(authored,prefab),
                     "bytes":prefab.stat().st_size,
                     "sha256":sha256(prefab)})
    skin=SHARED/"characters/humanoid/skeletons/female_base.ymt"
    character_root=SHARED/"characters"/variant_id
    character_root.mkdir(parents=True,exist_ok=True)
    xml=ET.Element("Character",version="1",
                   prefab="prefabs/characters/"+variant_id+".nprefab",
                   resourceOwner="humanoid")
    ET.SubElement(xml,"Resources",
                  model=prefix+"/models/"+variant_id+".ydd",
                  skeleton="characters/humanoid/skeletons/female_base.ymt",
                  material=prefix+"/materials/appearance.ymat",
                  textures=prefix+"/textures/appearance.ytd",
                  animationLibrary=CLIPS,
                  assembly=prefix+"/assembly.json")
    ET.SubElement(xml,"States",idle="idle",walking="walk",
                  running="run",sprinting="sprint",jumping="jump")
    profile=stage/"character.xml"
    profile.write_bytes(ET.tostring(xml,encoding="utf8",xml_declaration=True))
    copy_verified(profile,character_root/"character.xml")
    assembly={
        "schema":"northstar.character.assembly.v1",
        "id":variant_id,
        "quality":"original-RED4-crowd-mesh-LOD; native YCD reused",
        "runtimeModel":prefix+"/models/"+variant_id+".ydd",
        "skeleton":"characters/humanoid/skeletons/female_base.ymt",
        "nativeSkinCompanion":prefix+"/models/"+variant_id+".skeleton.ymt",
        "nativeJointCount":71,
        "sourceJointCount":18,
        "parts":[{"slot":row["slot"],"vertices":row["vertices"],
                  "triangles":row["triangles"],"material":row["material"]}
                 for row in sections],
        "materialLibrary":prefix+"/materials/appearance.ymat",
        "textureDictionary":prefix+"/textures/appearance.ytd",
        "animationCatalog":CLIPS,
        "hairSource":"characters/humanoid/variants/female_urban_01/source/hair/modern_bob.glb",
        "hairGeometry": "original-modern-bob; geometry shared among all 4 variants",
        "hairColor":hair_profile,
        "sourceModel":str(source),
        "sourceMeshSha256":sha256(source),
        "sourceTextureStem":source.stem,
        "runtimeVisualAccepted":False,
        "footContactVerified":False,
        "physicsCapsuleVerified":False,
        "distinctHairGeometry":False,
    }
    # Stable provenance: original source location may have been relocated,
    # but its byte-level SHA must still match the previously imported mesh.
    previous_assembly=target/"assembly.json"
    if previous_assembly.exists():
        previous=json.loads(previous_assembly.read_text("utf8"))
        if previous.get("sourceMeshSha256") != assembly["sourceMeshSha256"]:
            raise ValueError("Existing native variant uses different source geometry")
        assembly["sourceModel"]=previous.get("sourceModel",assembly["sourceModel"])
    authored_assembly=stage/"assembly_northstar.json"
    authored_assembly.write_text(json.dumps(assembly,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
    installed_assembly=target/"assembly.json"
    if installed_assembly.exists() and json.loads(installed_assembly.read_text("utf8"))==assembly:
        pass  # Same verified descriptor; JSON key order is not semantic.
    else:
        copy_verified(authored_assembly,installed_assembly)
    return {"id":variant_id,"source":str(source),"source_sha256":sha256(source),
            "model":prefix+"/models/"+variant_id+".ydd",
            "prefab":"prefabs/characters/"+variant_id+".nprefab",
            "skeleton":str(skin.relative_to(SHARED)).replace("\\","/"),
            "hair_profile":hair_profile,
            "hair_geom":assembly["hairGeometry"],
            "parts":sections,"source_meshes":sources,
            "files":statuses,"source_appearance":report["source_origin"]}


def main():
    # Do not overwrite the real RED4 garment/hair/face variants with
    # earlier same-geometry HD skins or lightweight crowd LOD.
    manifest=STAGE/"manifest.json"
    if manifest.is_file():
        active=__import__("json").loads(manifest.read_text("utf8"))
        if active.get("distinct_variation_upgrade"):
            raise RuntimeError(
                "Four source-backed distinct NPC variants are active. "
                "Rebuild with python -m tools.qa.build_cp77_distinct_hd_npcs; "
                "this legacy importer must not overwrite them.")
    # Never regenerate obsolete 128px crowd LOD over installed full-density
    # models. This separate preparer is retained only for archive provenance.
    hd_manifest=STAGE/"manifest.json"
    if hd_manifest.is_file():
        import json as _json
        if _json.loads(hd_manifest.read_text("utf8")).get("quality_upgrade"):
            raise RuntimeError(
                "HD character assets are active. Use "
                "python -m tools.qa.upgrade_crowd_npcs_hd instead of "
                "overwriting them with legacy crowd LOD.")
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--variant",action="append",choices=[x[0] for x in VARIANTS])
    args=parser.parse_args()
    requested=set(args.variant or [x[0] for x in VARIANTS])
    results=[]
    for entry in VARIANTS:
        if entry[0] not in requested:continue
        result=build_one(*entry)
        results.append(result)
        print("BUILT",result["id"],"MESHES",len(result["parts"]),
              "VERTICES",sum(p["vertices"] for p in result["parts"]),
              "HAIR_COLOR",result["hair_profile"],flush=True)
    manifest={
        "schema":"northstar.cp77.crowd_appearance_variants.v1",
        "scope":"private-local-copyright-restricted",
        "original_installation_modified":False,
        "high_definition_canonical_modified":False,
        "variant_count":len(results),
        "variants":results,
        "limitations":[
            "All appearances are original lower-LOD RED4 crowd clothing meshes",
            "Hair geometry uses the same high-detail modern_bob skinned source; colors differ",
            "Hair strand simulation and facial morphs have not been validated",
            "GPU visual, ground alignment, collision and long-run performance need manual acceptance",
        ]
    }
    STAGE.mkdir(parents=True,exist_ok=True)
    dst=STAGE/"manifest.json"
    dst.write_text(json.dumps(manifest,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
    print("MANIFEST",dst,flush=True)

if __name__=="__main__":
    main()
