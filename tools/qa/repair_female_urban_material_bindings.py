#!/usr/bin/env python3
"""Repair per-role PBR maps of a native female humanoid.

Retains the source-authored 01_ca_pale material, preserves all five member
names/IDs and generates a new YTD that contains both extracted verified
body textures and native NorthStar clothing textures.
"""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[2]
BASE=ROOT/"engine/northstarcpp/resources/sharedAssets/characters/humanoid/variants/female_urban_01"
PREFIX="characters/humanoid/variants/female_urban_01"
PACKERS=ROOT.parent/"Tools"
STAGING=ROOT/"out/qa/female_urban_texture_staging"
BACKUPS=ROOT/"out/qa/female_urban_materials_backup"
SOURCES={
 "body_albedo":"source/original_01_ca_pale/albedo.png",
 "body_normal":"source/original_01_ca_pale/normal_xyz.png",
 "body_roughness":"source/original_01_ca_pale/roughness_r.png",
 "skin":"source/textures/skin.png",
 "jacket":"source/textures/jacket.png",
 "pants":"source/textures/pants.png",
 "boots":"source/textures/boots.png",
}

def call(exe,*args):
 p=subprocess.run([str(PACKERS/exe),*map(str,args)],
                  capture_output=True,text=True,encoding="utf-8",
                  errors="replace",timeout=100)
 if p.returncode:raise RuntimeError(exe+" "+str(p.returncode)+": "+(p.stdout+p.stderr)[-1600:])
 return p.stdout.strip()

def repair(apply:bool):
 path=BASE/"materials/urban.ymat.xml"
 original=path.read_bytes()
 tree=ET.fromstring(original)
 materials={m.get("name"):m for m in tree.findall("Material")}
 if list(materials)!=["01_ca_pale","skin","jacket","pants","boots"]:
  raise ValueError("Material member migration must preserve five stable identities")
 for name,mat in materials.items():
  texture=mat.find("Textures")
  if texture is None:raise ValueError("Missing material textures")
  texture.clear()
  roles=("body_albedo","body_normal","body_roughness") if name in {"01_ca_pale","skin"} else (name,)
  slots=("base_color","normal","roughness") if len(roles)==3 else ("base_color",)
  for role,slot in zip(roles,slots):
   ET.SubElement(texture,"Texture",slot=slot,
                 ref=PREFIX+"/textures/urban.ytd@"+role)
  if name in {"jacket","pants","boots"}:
   params=mat.find("Params")
   if params is not None:
    for param in params:
     if param.get("name")=="roughness":
      param.set("value",{"jacket":"0.75","pants":"0.87","boots":"0.63"}[name])
     if param.get("name")=="metallic":
      param.set("value",{"jacket":"0.03","pants":"0","boots":"0.05"}[name])
 ET.indent(tree,space="  ")
 xml=ET.tostring(tree,encoding="utf-8",xml_declaration=True)+b"\n"
 if apply:
  STAGING.mkdir(parents=True,exist_ok=True)
  BACKUPS.mkdir(parents=True,exist_ok=True)
  for name,source in SOURCES.items():
   raw=BASE/source
   if not raw.is_file():raise FileNotFoundError(raw)
   dest=STAGING/(name+".png")
   if dest.exists() and dest.read_bytes()!=raw.read_bytes():
    dest.unlink()
   if not dest.exists():shutil.copy2(raw,dest)
  for name,original_path in {
      "urban.ymat.xml":path,
      "urban.ymat":BASE/"materials/urban.ymat",
      "urban.ytd":BASE/"textures/urban.ytd",
  }.items():
   dest=BACKUPS/name
   if not dest.exists():shutil.copy2(original_path,dest)
  path.write_bytes(xml)
  call("northstar-ytd-packer.exe","pack","--input",STAGING,
       "--output",BASE/"textures/urban.ytd","--mips","--force")
  call("northstar-ymat-packer.exe","pack","--input",path,
       "--output",BASE/"materials/urban.ymat","--force")
  checks={
     "texture":call("northstar-ytd-packer.exe","verify","--input",BASE/"textures/urban.ytd"),
     "material":call("northstar-ymat-packer.exe","verify","--input",BASE/"materials/urban.ymat"),
  }
 else:checks={}
 return {"schema":"northstar.female-urban-pbr-role-audit.v1","roles":{
   name:("body_albedo" if name in {"01_ca_pale","skin"} else name)
   for name in materials},"staged_textures":len(SOURCES),
   "xml_sha256":hashlib.sha256(xml).hexdigest(),"verifications":checks}

if __name__=="__main__":
 p=argparse.ArgumentParser();p.add_argument("--apply",action="store_true")
 a=p.parse_args();print(json.dumps(repair(a.apply)))
