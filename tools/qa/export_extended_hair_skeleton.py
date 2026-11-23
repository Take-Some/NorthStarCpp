#!/usr/bin/env python3
"""Lossless source hair skin binding sidecars for NorthStar's future extension host.

No claim of runtime Extended Hair Skeleton support: this retains ORIGINAL glTF
joint palettes, inverse bind matrices, per-vertex eight influences, and source
hair section material identities alongside current 71-joint native models.
"""
from __future__ import annotations
import argparse,hashlib,json,math,struct,sys,zlib
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.build_native_female_character import read_glb,accessor
from tools.qa import build_female_urban_hd as hd

SHARED=hd.SHARED
INVENTORY=ROOT/"out/qa/cp77_real_variants/source_inventory.json"
DEPENDENCIES=ROOT/"out/qa/cp77_real_variants/source_material_dependencies.json"
PACK=struct.Struct("<4H4f4H4f")

def extract(path:Path,native:dict):
    doc,blob=read_glb(path)
    skin=doc["skins"][0]
    ids=skin["joints"]
    if "inverseBindMatrices" not in skin:
        raise ValueError("Original hair IBM missing")
    ibms=accessor(doc,blob,skin["inverseBindMatrices"])
    if len(ibms)!=len(ids):raise ValueError("Joint and IBM count mismatch")
    nodes=doc["nodes"]
    joints=[]
    extra_names=[]
    extra_index={}
    for node_id in ids:
        name=nodes[node_id].get('name')
        if name not in native and name not in extra_index:
            extra_index[name]=len(native)+len(extra_names)
            extra_names.append(name)
    if len(native)+len(extra_names)>256:
        raise ValueError('Extended hair palette exceeds runtime 256 joints')
    for i,(node_id,ibm) in enumerate(zip(ids,ibms)):
        node=nodes[node_id]
        if len(ibm)!=16 or any(not math.isfinite(v) for v in ibm):
            raise ValueError("Invalid source IBM")
        joints.append({"sourcePaletteIndex":i,"nodeIndex":node_id,
          "name":node.get("name",str(node_id)),
          "nativeAnchor":native.get(node.get("name")),
          "combinedPaletteIndex":native.get(node.get("name"),extra_index.get(node.get("name"))),
          "originalParentIndex":None,
          "requiresParentVerification":node.get("name") not in native,
          "originalInverseBindMatrix":list(ibm)})
    sections=[]
    data=bytearray()
    for mi,mesh in enumerate(doc["meshes"]):
        if len(mesh["primitives"])!=1:raise ValueError("Non-single hair mesh primitive")
        prim=mesh["primitives"][0];a=prim["attributes"]
        mandatory=("POSITION","NORMAL","TEXCOORD_0","JOINTS_0","WEIGHTS_0")
        if any(k not in a for k in mandatory):raise ValueError("Missing skin attributes")
        js0=accessor(doc,blob,a["JOINTS_0"])
        ws0=accessor(doc,blob,a["WEIGHTS_0"])
        if ("JOINTS_1" in a)!=("WEIGHTS_1" in a):
            raise ValueError("Incomplete second influence stream")
        js1=accessor(doc,blob,a["JOINTS_1"]) if "JOINTS_1" in a else [(0,)*4]*len(js0)
        ws1=accessor(doc,blob,a["WEIGHTS_1"]) if "WEIGHTS_1" in a else [(0.,)*4]*len(js0)
        if len({len(js0),len(ws0),len(js1),len(ws1)})!=1:
            raise ValueError("Hair skin streams have different lengths")
        begin=len(data)
        for j0,w0,j1,w1 in zip(js0,ws0,js1,ws1):
            ids8=tuple(int(j) for j in j0+j1)
            weights=tuple(float(w) for w in w0+w1)
            if any(j<0 or j>=len(ids) for j in ids8):
                raise ValueError("Original joint index out of range")
            if not all(math.isfinite(w) and 0<=w<=1 for w in weights):
                raise ValueError("Invalid source hair weight")
            if abs(sum(weights)-1)>0.02:raise ValueError("Source hair weights unnormalized")
            data.extend(PACK.pack(*ids8[:4],*weights[:4],*ids8[4:],*weights[4:]))
        count=len(js0)
        expected=PACK.size*count
        if len(data)-begin!=expected:raise ValueError("Missing source skin data")
        sections.append({"sourceMeshIndex":mi,"vertexCount":count,
            "skinByteOffset":begin,"skinByteCount":expected,
            "sourceMaterialIndex":prim.get("material"),
            "attributesPresent":sorted(a),
            "hasTangents":"TANGENT" in a,"hasUV1":"TEXCOORD_1" in a})
    return joints,sections,bytes(data)

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--output",type=Path,
                    default=ROOT/"out/qa/extended_hair_source_export.json")
    ap.add_argument("--install",action="store_true",
                    help="Install verified source sidecars into sharedAssets; does not activate runtime skinning")
    args=ap.parse_args()
    inv=json.loads(INVENTORY.read_text("utf8"))["source_items"]
    dep=json.loads(DEPENDENCIES.read_text("utf8"))["items"]
    _,native,_=hd.target_skeleton()
    items={"modern_bob":hd.VAR/"source/hair/modern_bob.glb"}
    for name in ("pixie_hair","corporate_hair"):
        entries=inv[name]["glb"]
        if len(entries)!=1:raise ValueError("Ambiguous hair source")
        items[name]=Path(entries[0]["path"])
    result={"schema":"northstar.character.hair-extension-source.v1",
            "runtimeExtensionImplemented":False,"items":{}}
    output=ROOT/"out/qa/extended_hair_sources"
    output.mkdir(parents=True,exist_ok=True)
    for name,path in items.items():
        joints,sections,payload=extract(path,native)
        compressed=zlib.compress(payload,9)
        binary=output/(name+".skin8.zlib")
        binary.write_bytes(compressed)
        dependency=dep.get(path.stem,{})
        mats=[x.get("source_material") for x in dependency.get("sections",[])]
        manifest={"schema":"northstar.character.extended-hair-bind.v1",
          "id":name,"sourceGLB":str(path),
          "sourceGLBSHA256":hashlib.sha256(path.read_bytes()).hexdigest(),
          "sourceJointCount":len(joints),"nativeSkeletonJointCount":len(native),
          "combinedPaletteJointCount":max(len(native),max(j['combinedPaletteIndex'] for j in joints)+1),
          "sourceToCombinedPalette":[j["combinedPaletteIndex"] for j in joints],
          "extraJointsRequireParentVerification":True,
          "nativeJointAnchors":sum(x["nativeAnchor"] is not None for x in joints),
          "sourceJoints":joints,"sections":sections,
          "sourceMaterialSlots":mats,
          "skinStreamFormat":"LE 4xU16 4xF32 4xU16 4xF32",
          "uncompressedSkinBytes":len(payload),
          "skinStreamSHA256":hashlib.sha256(payload).hexdigest(),
          "compressedStreamSHA256":hashlib.sha256(compressed).hexdigest(),
          "compressedStream":binary.name,
          "renderVisualApproved":False,"runtimeExtensionImplemented":False}
        (output/(name+".hairbind.json")).write_text(
            json.dumps(manifest,indent=2)+"\n","utf8")
        assert zlib.decompress(binary.read_bytes())==payload
        if args.install:
            # Source-sidecar is deliberately inert until a verified runtime
            # extended-skeleton loader and GPU palette implementation exist.
            from shutil import copy2
            target=SHARED/"characters/humanoid/hair_bindings"/name
            target.mkdir(parents=True,exist_ok=True)
            for item in (binary,output/(name+".hairbind.json")):
                installed=target/item.name
                copy2(item,installed)
                if hashlib.sha256(installed.read_bytes()).hexdigest()!=hashlib.sha256(item.read_bytes()).hexdigest():
                    raise IOError("Hair binding copy integrity failure")

        result["items"][name]={"joints":len(joints),"sections":len(sections),
            "vertices":sum(s["vertexCount"] for s in sections),
            "sourceMaterialSlots":list(dict.fromkeys(mats)),
            "sourceBindingPreserved":True,
            "runtimeExtensionImplemented":False}
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(json.dumps(result,indent=2)+"\n","utf8")
    print(json.dumps(result,indent=2))
if __name__=="__main__":main()
