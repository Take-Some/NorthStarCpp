#!/usr/bin/env python3
"""Import exact local-game RED4 MI->MLSetup/MLMask/MLTemplate/XBM dependencies.

Fails closed on any mismatched existing source. Never changes installed game,
replaces authored YMAT, or invents texture references.
"""
from __future__ import annotations
import argparse,hashlib,json,shutil
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
STAGE=ROOT/"out/qa/cp77_opt_round6/mi_multilayer_source"
PNG_SIG=bytes((137,80,78,71,13,10,26,10))
def longpath(f):
    s=str(f.resolve())
    return "\\\\?\\"+s if len(s)>=225 and not s.startswith("\\\\?\\") else s
def equivalent(a,b):
    if a.read_bytes()==b.read_bytes():return True
    if a.name.endswith(".json"):
        first=json.loads(a.read_text(encoding="utf8"))
        second=json.loads(b.read_text(encoding="utf8"))
        # WolvenKit version metadata can differ while the authoritative
        # RED4 material payload is identical.
        if "Data" in first and "Data" in second:
            return first["Data"]["RootChunk"]==second["Data"]["RootChunk"]
        return first==second
    if a.suffix==".masklist":
        return a.read_text(encoding="utf-8-sig").splitlines()==b.read_text(encoding="utf-8-sig").splitlines()
    if a.suffix==".png":
        try:
            from PIL import Image,ImageChops
            with Image.open(longpath(a)) as first,Image.open(longpath(b)) as second:
                return first.mode==second.mode and first.size==second.size and ImageChops.difference(first,second).getbbox() is None
        except ImportError:return False
    return False
def run(apply):
    slots=json.loads((STAGE/"verified_source_slots.json").read_text(encoding="utf8"))
    refs=json.loads((STAGE/"exact_sources.json").read_text(encoding="utf8"))
    masks=json.loads((STAGE/"mask_export_manifest.json").read_text(encoding="utf8"))
    templates=json.loads((STAGE/"missing_templates.json").read_text(encoding="utf8"))
    xbm=json.loads((STAGE/"missing_template_xbm.json").read_text(encoding="utf8"))
    ops=[]
    for ref in refs:
        if ref.endswith(".mlsetup"):
            src=STAGE/"raw"/Path(ref).with_suffix(".mlsetup.json")
            ops.append((src,PROJECT/"cp77_multilayer_raw"/Path(ref).with_suffix(".mlsetup.json")))
        elif ref.endswith(".mlmask"):
            ops.append((STAGE/"raw"/Path(ref),PROJECT/"cp77_full_masks_raw"/Path(ref)))
    for ref in templates:
        ops.append((STAGE/"raw"/Path(ref).with_suffix(".mltemplate.json"),
                    PROJECT/"cp77_full_templates_raw"/Path(ref).with_suffix(".mltemplate.json")))
    for item in masks:
        if not item["valid"]:raise RuntimeError("Original MLMask not verified")
        ref=item["ref"];folder=Path(item["folder"])
        src=folder/(Path(ref).stem+".masklist")
        dest=PROJECT/"cp77_full_masks_export"/Path(ref).with_suffix(".masklist")
        lines=[x.strip() for x in src.read_text(encoding="utf-8-sig").splitlines() if x.strip()]
        if len(lines)!=item["layer_count"]:raise RuntimeError("Original MLMask layer count changed")
        ops.append((src,dest))
        for line in lines:
            rel=Path(line)
            if rel.is_absolute() or ".." in rel.parts:raise RuntimeError("Unsafe mask slice path")
            ops.append((folder/rel,dest.parent/rel))
    for i,ref in enumerate(xbm):
        src=STAGE/("xbm_export_"+str(i))/(Path(ref).stem+".png")
        ops.append((src,PROJECT/"cp77_additional_textures_png"/Path(ref).with_suffix(".png")))
        ops.append((STAGE/"raw"/Path(ref),PROJECT/"cp77_additional_textures_raw"/Path(ref)))
    # Transaction preflight: source and destination conflicts are checked
    # before ANY new private project file is created.
    existing=0
    for src,dst in ops:
        if not src.is_file():raise FileNotFoundError(src)
        if src.suffix==".png":
            with open(longpath(src),"rb") as f:
                if f.read(8)!=PNG_SIG:raise ValueError("Invalid original source PNG: "+str(src))
        if dst.is_file():
            if not equivalent(src,dst):
                raise RuntimeError("Existing original source differs: "+str(dst))
            existing+=1
    if apply:
        for src,dst in ops:
            if dst.is_file():continue
            dst.parent.mkdir(parents=True,exist_ok=True)
            shutil.copyfile(longpath(src),longpath(dst))
        (PROJECT/"cp77_mi_multilayer_source_slots.json").write_text(
            json.dumps({"schema":"northstar.cp77.mi-native-multilayer-source.v1",
                        "slots":slots},ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    return {"status":"imported" if apply else "verified",
            "source_slots":len(slots),"operations":len(ops),
            "existing_semantically_identical":existing,
            "new_files":len(ops)-existing if apply else 0,
            "new_templates":len(templates),"new_xbm":len(xbm)}
if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--apply",action="store_true")
    args=parser.parse_args()
    print(json.dumps(run(args.apply),ensure_ascii=False,indent=2))
