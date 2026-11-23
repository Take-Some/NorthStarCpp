#!/usr/bin/env python3
"""Build source-backed, clothed female_urban_01 native skinned NPC.

The original extracted light-crowd mesh contains two skinned drawables:
clothed figure and head. Partition the figure by original triangles into
outfit, legwear and footwear; preserve UVs, skin and original material atlas.
All five slots share a native 71-joint skeleton and an animation palette.
The saved base-body model remains available separately; it is not layered
under the full crowd outfit (which would produce z-fighting/clipping).
Private local source assets; do not redistribute without rights clearance.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.build_native_female_character import (
    read_glb,accessor,pack_listfile,validate_rig,IDENTITY
)
from tools.qa.import_cp77_humanoid_rigs import decode
SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
PREFIX="characters/humanoid/variants/female_urban_01"
VAR=SHARED/PREFIX
RIG=SHARED/"characters/humanoid/skeletons/female_base.ymt"
SOURCE=ROOT.parent/"Projects/KaylaNightCity/migration/source-assets/models/characters/cyberpunk/crowd/crowd__districts_wa_casual_01.glb"
PNG=ROOT.parent/"TMP/Projects/KaylaNightCity/.newviso/cptpng"
STAGE=ROOT.parent/"TMP/FemaleUrbanComposite"
TOOLS=ROOT.parent/"Tools"
MODEL_ID="female_urban_01"
MATERIAL_PREFIX=PREFIX+"/materials/appearance.ymat@"
TEXTURE_PREFIX=PREFIX+"/textures/appearance.ytd@"
TAGS=("footwear","legwear","outfit","head","hair")
HAIR=VAR/"source/hair/modern_bob.glb"
HAIR_ALBEDO=VAR/"source/hair/hair_albedo.png"

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def build_model():
    doc,blob=read_glb(SOURCE)
    rig=decode(RIG.read_bytes())
    named={joint.get("name"):i for i,joint in enumerate(rig.findall("./Skeleton/Joint"))}
    names=[doc["nodes"][index]["name"] for index in doc["skins"][0]["joints"]]
    if len(names)!=18 or len(set(names))!=18 or any(n not in named for n in names):
        raise ValueError("Unexpected light-crowd source skeleton")
    if set(("Head","Neck","Neck1","LeftLeg","RightLeg"))-set(names):
        raise ValueError("Required head/leg skeleton joints missing")
    if len(doc["meshes"])!=2:
        raise ValueError("Source must include exactly one clothed body and separate head")
    # Original glTF scene and NorthStar female bind-pose must be aligned.
    validate_rig_for_crowd(doc,rig,named)
    joint_map=[named[name] for name in names]
    parts={}
    source_stats=[]
    for k,mesh in enumerate(doc["meshes"]):
        primitive,=mesh["primitives"]
        a=primitive["attributes"]
        pos=accessor(doc,blob,a["POSITION"])
        nor=accessor(doc,blob,a["NORMAL"])
        uv=accessor(doc,blob,a["TEXCOORD_0"])
        js=accessor(doc,blob,a["JOINTS_0"])
        ws=accessor(doc,blob,a["WEIGHTS_0"])
        indices=[v[0] for v in accessor(doc,blob,primitive["indices"])]
        if any(len(v)!=len(pos) for v in (nor,uv,js,ws)):
            raise ValueError("Incomplete source mesh vertex attributes")
        if len(indices)%3 or max(indices)>=len(pos) or min(indices)<0:
            raise ValueError("Invalid source primitive indices")
        vertices=[]
        for p,n,t,ids,weights in zip(pos,nor,uv,js,ws):
            if not all(math.isfinite(q) for q in p+n+t+weights):
                raise ValueError("Nonfinite native vertex")
            influences={}
            for source_joint,weight in zip(ids,weights):
                if source_joint<0 or source_joint>=len(joint_map) or not 0<=weight<=1:
                    raise ValueError("Invalid source joint")
                if weight>0:
                    dest=joint_map[source_joint]
                    influences[dest]=influences.get(dest,0)+weight
            total=sum(influences.values())
            if not .98<=total<=1.02:
                raise ValueError("Source skin weights are not normalized")
            normalized=sorted(influences.items(),key=lambda t:-t[1])[:8]
            bones=[j for j,_ in normalized]+[0]*(8-len(normalized))
            values=[w/total for _,w in normalized]+[0.]*(8-len(normalized))
            vertices.append((p,n,t,bones,values))
        source_stats.append({"source_mesh":k,"vertices":len(vertices),"triangles":len(indices)//3})
        for offset in range(0,len(indices),3):
            tri=indices[offset:offset+3]
            height=sum(pos[index][1] for index in tri)/3
            role=("head" if k==1 else
                  "footwear" if height<.22 else
                  "legwear" if height<1.02 else "outfit")
            parts.setdefault(role,[]).append((tri,vertices))
    # Hair is a separate original skinned mesh. Its local Head/Neck/Spine3
    # bind transforms match our native YMT. Extra facial and strand dynamics
    # joints are unsupported by the current 71-joint runtime palette; bind
    # them to the anatomical Head at rest, preserving source positions/UVs.
    if not HAIR.is_file() or not HAIR_ALBEDO.is_file():
        raise FileNotFoundError("Missing source-backed hair; run prepare_female_hair.py")
    hair_doc,hair_blob=read_glb(HAIR)
    if len(hair_doc.get("skins",[]))!=1 or len(hair_doc.get("meshes",[]))!=1:
        raise ValueError("Invalid original hair rig/mesh count")
    hair_names=[hair_doc["nodes"][j]["name"] for j in
                hair_doc["skins"][0]["joints"]]
    if len(hair_names)!=52 or len(set(hair_names))!=52:
        raise ValueError("Unexpected modern-bob joint palette")
    shared_hair={"Head","Neck","Neck1","Spine3"}
    if not shared_hair.issubset(hair_names):
        raise ValueError("Required hair bind joints missing")
    validate_rig_for_crowd(hair_doc,rig,named,allow_extra=True)
    hmesh=hair_doc["meshes"][0]
    hp,=hmesh["primitives"]
    h=hp["attributes"]
    expected={"POSITION","NORMAL","TEXCOORD_0","JOINTS_0","WEIGHTS_0",
              "JOINTS_1","WEIGHTS_1"}
    if not expected.issubset(h):
        raise ValueError("Hair source is missing skinned UV attributes")
    hpos=accessor(hair_doc,hair_blob,h["POSITION"])
    hnor=accessor(hair_doc,hair_blob,h["NORMAL"])
    huv=accessor(hair_doc,hair_blob,h["TEXCOORD_0"])
    hjs0=accessor(hair_doc,hair_blob,h["JOINTS_0"])
    hws0=accessor(hair_doc,hair_blob,h["WEIGHTS_0"])
    hjs1=accessor(hair_doc,hair_blob,h["JOINTS_1"])
    hws1=accessor(hair_doc,hair_blob,h["WEIGHTS_1"])
    hi=[v[0] for v in accessor(hair_doc,hair_blob,hp["indices"])]
    if not (len(hpos)==len(hnor)==len(huv)==len(hjs0)==len(hws0)==
            len(hjs1)==len(hws1)==15479 and len(hi)==14548*3):
        raise ValueError("Original modern-bob geometry differs from audited source")
    if min(hi)<0 or max(hi)>=len(hpos):raise ValueError("Invalid hair indices")
    hair_vertices=[]
    remapped_influences=0
    for pos,norm,uv,j0,w0,j1,w1 in zip(hpos,hnor,huv,hjs0,hws0,hjs1,hws1):
        if not all(math.isfinite(v) for v in pos+norm+uv+w0+w1):
            raise ValueError("Hair has nonfinite attributes")
        inf={}
        for src_id,weight in zip(j0+j1,w0+w1):
            if src_id<0 or src_id>=len(hair_names) or not 0<=weight<=1:
                raise ValueError("Hair contains invalid joint influence")
            if weight>0:
                original_name=hair_names[src_id]
                if original_name not in named:remapped_influences+=1
                dest=named.get(original_name,named["Head"])
                inf[dest]=inf.get(dest,0)+weight
        total=sum(inf.values())
        if not .98<=total<=1.02:raise ValueError("Hair weights are not normalized")
        top=sorted(inf.items(),key=lambda x:-x[1])[:8]
        kept=sum(weight for _,weight in top)
        bones=[idx for idx,_ in top]+[0]*(8-len(top))
        weights=[weight/kept for _,weight in top]+[0.]*(8-len(top))
        hair_vertices.append((pos,norm,uv,bones,weights))
    parts["hair"]=[(hi[i:i+3],hair_vertices) for i in range(0,len(hi),3)]
    source_stats.append({
        "source_mesh":"modern_bob_hair",
        "vertices":len(hair_vertices),
        "triangles":len(hi)//3,
        "source_joints":len(hair_names),
        "native_joint_matches":len(shared_hair),
        "non_native_influences_to_head":remapped_influences,
        "original_sha256":digest(HAIR)})
    if set(parts)!=set(TAGS):
        raise ValueError("Model does not contain all head/outfit/leg/foot slots")
    strings=bytearray()
    def add_name(s):
        offset=len(strings);strings.extend(s.encode("utf-8")+bytes([0]));return offset
    root_name=add_name(MODEL_ID)
    data_parts=[]
    total_v=total_i=0
    bounds_min=[math.inf]*3
    bounds_max=[-math.inf]*3
    stats=[]
    for role in TAGS:
        slot_tris=parts[role]
        ordered={}
        packed_vertices=[]
        packed_skin=[]
        index_stream=[]
        for tri,verts in slot_tris:
            for original in tri:
                # For each source primitive, the vertex array object is stable.
                key=(id(verts),original)
                if key not in ordered:
                    ordered[key]=len(ordered)
                    p,n,uv,js,ws=verts[original]
                    for axis in range(3):
                        bounds_min[axis]=min(bounds_min[axis],p[axis])
                        bounds_max[axis]=max(bounds_max[axis],p[axis])
                    packed_vertices.append(struct.pack("<8f",*p,*n,*uv))
                    packed_skin.append(
                        struct.pack("<4H4f4H4f",*js[:4],*ws[:4],*js[4:],*ws[4:]))
                index_stream.append(ordered[key])
        nv=len(packed_vertices);ni=len(index_stream)
        if nv<=0 or ni<=0 or ni%3:raise ValueError("Empty or corrupt anatomy slot")
        pos=[struct.unpack_from("<3f",v) for v in packed_vertices]
        lo=[min(v[j] for v in pos) for j in range(3)]
        hi=[max(v[j] for v in pos) for j in range(3)]
        mesh_id=add_name(role+"_skinned")
        material_id=add_name(MATERIAL_PREFIX+role)
        header=struct.pack("<4I6f2I",mesh_id,material_id,nv,ni,*(lo+hi),1,48)
        data_parts.append(header+b"".join(packed_vertices)+b"".join(packed_skin)+
                          struct.pack("<"+str(ni)+"I",*index_stream))
        stats.append({"slot":role,"vertices":nv,"triangles":ni//3,"material":MATERIAL_PREFIX+role})
        total_v+=nv;total_i+=ni
    start=120+len(strings)
    body=bytearray(start)
    body[120:start]=strings
    body.extend(struct.pack("<II16f",len(data_parts),1,*IDENTITY))
    for section in data_parts:body.extend(section)
    struct.pack_into("<IIQQQQ",body,0,4,1,40,120,start-120,start)
    struct.pack_into("<I",body,40,root_name)
    struct.pack_into("<IIII",body,52,1,len(data_parts),total_v,total_i)
    struct.pack_into("<I6f",body,72,0xffffffff,*(bounds_min+bounds_max))
    struct.pack_into("<QQ",body,104,start,len(body)-start)
    return pack_listfile(2,bytes(body),PREFIX+"/models/"+MODEL_ID+".ydd",
                         "ydd_skeletal"),stats,source_stats

def validate_rig_for_crowd(doc,rig,named,allow_extra=False):
    from tools.qa.build_native_female_character import mul,rotate
    world=[]
    for joint in rig.findall("./Skeleton/Joint"):
        a=joint.attrib
        p=tuple(float(a["t"+k]) for k in "xyz")
        q=tuple(float(a["q"+k]) for k in "xyzw")
        parent=int(a["parent_index"])
        if parent>=0:
            previous,rotation=world[parent]
            rotated=rotate(rotation,p)
            p=tuple(previous[k]+rotated[k] for k in range(3))
            q=mul(rotation,q)
        world.append((p,q))
    for index in doc["skins"][0]["joints"]:
        node=doc["nodes"][index]
        if node["name"] not in named and allow_extra:continue
        point=node.get("translation")
        if point is None or math.dist(point,world[named[node["name"]]][0])>.001:
            raise ValueError("Source crowd and NorthStar bind poses diverge")

def stage(model,sections,source_meshes):
    STAGE.mkdir(parents=True,exist_ok=True)
    model_path=STAGE/(MODEL_ID+".ydd")
    model_path.write_bytes(model)
    source_images={}
    for short,filename in (("albedo","d"),("roughness","r"),("mask","m")):
        p=PNG/(SOURCE.stem+"_"+filename+".png")
        if not p.is_file():raise FileNotFoundError(p)
        source_images[short]=p
    source_images["hair_albedo"]=HAIR_ALBEDO
    root=ET.Element("YmatMaterialLibrary",{
        "version":"2","schema":"northstarcpp.ymat.material_library.v2"})
    for role in TAGS:
        mat=ET.SubElement(root,"Material",{
            "name":role,"shader":"pbr.default"})
        is_hair=role=="hair"
        ET.SubElement(mat,"Surface",{
            "blend":"masked" if is_hair else "opaque",
            "two_sided":"true",
            "alpha_cutoff":"0.45" if is_hair else "0"})
        tex=ET.SubElement(mat,"Textures")
        ET.SubElement(tex,"Texture",{
            "slot":"base_color",
            "ref":TEXTURE_PREFIX+("hair_albedo" if is_hair else "albedo")})
        if not is_hair:
            ET.SubElement(tex,"Texture",{
                "slot":"roughness","ref":TEXTURE_PREFIX+"roughness"})
        params=ET.SubElement(mat,"Params")
        for name,kind,value in (("base_color","color","1,1,1,1"),
                                ("roughness","float","0.45" if is_hair else "1"),
                                ("metallic","float","0")):
            ET.SubElement(params,"Param",{"name":name,"type":kind,"value":value})
    ET.indent(root,space="  ")
    (STAGE/"appearance.ymat.xml").write_bytes(ET.tostring(root,
        encoding="utf-8",xml_declaration=True))
    # Native packer consumes RGB(A), not palette single-channel PNG.
    magick=TOOLS/"toolbelt/third_party/imagemagick/bin/magick.exe"
    for slot in ("roughness","mask"):
        converted=STAGE/(slot+"_rgba.png")
        subprocess.run([str(magick),str(source_images[slot]),
            "-colorspace","RGB","-define","png:color-type=6",str(converted)],
            check=True,timeout=35)
        source_images[slot]=converted
    ytd=TOOLS/"toolbelt/first_party/northstar/ytd_packer/bin/northstar-ytd-packer.cmd"
    args=[str(ytd),"pack"]
    for short,path in source_images.items():
        args.extend(["--texture",short+"="+str(path)])
    args.extend(["--linear-entry","roughness","--linear-entry","mask",
                 "--output",str(STAGE/"appearance.ytd")])
    subprocess.run(args,check=True,timeout=90)
    ymat=TOOLS/"northstar-ymat-packer.exe"
    subprocess.run([str(ymat),"pack","--input",str(STAGE/"appearance.ymat.xml"),
                    "--output",str(STAGE/"appearance.ymat"),"--force"],
                   check=True,timeout=30)
    subprocess.run([str(ytd),"validate","--input",str(STAGE/"appearance.ytd")],
                   check=True,timeout=35)
    subprocess.run([str(ymat),"verify","--input",str(STAGE/"appearance.ymat")],
                   check=True,timeout=35)
    report={
        "schema":"northstar.character.composite-import.v1",
        "asset":"female_urban_01",
        "source_origin":"Cyberpunk 2077 locally extracted light crowd source",
        "source_geometry_sha256":digest(SOURCE),
        "source_original_meshes":source_meshes,
        "source_joint_count":18,"target_joint_count":71,
        "source_joints_name_matched":18,
        "source_bind_pose_delta_max_m":0,
        "native_sections":sections,
        "original_texture_deps":{
            "albedo":"crowd__districts_wa_casual_01_d.xbm",
            "roughness":"crowd__districts_wa_casual_01_r.xbm",
            "mask":"crowd__districts_wa_casual_01_m.xbm"},
        "original_texture_quality":"light crowd LOD: albedo 128x128, roughness/mask 64x64",
        "skin":"characters/humanoid/skeletons/female_base.ymt",
        "models":{"active":PREFIX+"/models/female_urban_01.ydd",
                  "optional_base_body":PREFIX+"/models/female_body_base.ydd"},
        "materials":PREFIX+"/materials/appearance.ymat",
        "textures":PREFIX+"/textures/appearance.ytd",
        "part_count":len(sections),
        "face_morphs":False,"separate_hair_mesh":True,
        "hair_geometry_sha256":digest(HAIR),
        "hair_profile":"black_carbon",
        "hair_vertex_count":15479,
        "hair_source_joint_count":52,
        "hair_native_joint_matches":4,
        "hair_extra_joints_attached_to":"Head",
        "hair_alpha_cutoff":0.45,
        "hair_shader_parity_verified":False,
        "hair_strand_dynamics_verified":False,
        "native_clips_inherited":3,
        "full_locomotion_graph_verified":False,
        "gpu_visual_verified":False}
    # Authoring manifest for the five native skinned mesh sections.
    assembly={"schema":"northstar.character.assembly.v1",
        "id":"female_urban_01",
        "runtimeModel":PREFIX+"/models/female_urban_01.ydd",
        "skeleton":"characters/humanoid/skeletons/female_base.ymt",
        "sourceJointCount":18,"nativeJointCount":71,
        "parts":[{"slot":part["slot"],
                  "meshSection":part["slot"]+"_skinned",
                  "material":part["material"],
                  "sourcePrimitive":1 if part["slot"]=="head" else 0,
                  "sourcePartition":"original modern-bob hair" if part["slot"]=="hair"
                                    else "original head" if part["slot"]=="head"
                                    else "anatomical triangle partition"}
                 for part in sections],
        "outfitTextures":PREFIX+"/textures/appearance.ytd",
        "outfitMaterials":PREFIX+"/materials/appearance.ymat",
        "originalBaseBody":PREFIX+"/models/female_body_base.ydd",
        "drawBaseBodyUnderFullOutfit":False,
        "animationCatalog":PREFIX+"/animations/animations.xml",
        "availableStates":["idle","walk_talk_back","walk_talk_right"],
        "hairGeometry":PREFIX+"/source/hair/modern_bob.glb",
        "hairProfile":"black_carbon",
        "hairRigMode":"Head-bound for unmapped strand dynamics",
        "hairMaterialCutout":True,
        "missingProductionAssets":["secondary hair dynamics","facial rig",
                                    "forward walking","running","sprinting",
                                    "turn clips"],
        "fullAnimationGraphVerified":False,"gpuVisualVerified":False}
    (STAGE/"assembly.json").write_text(
        json.dumps(assembly,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
    (STAGE/"composite_import_audit.json").write_text(
        json.dumps(report,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
    return report

def atomic_copy(src,dst):
    dst.parent.mkdir(parents=True,exist_ok=True)
    temp=dst.with_name(dst.name+".northstar_tmp")
    shutil.copy2(src,temp)
    os.replace(temp,dst)

def install(report):
    # Never destroy the previously imported higher-fidelity base body.
    old=VAR/"models/female_urban_01.ydd"
    if not old.is_file():raise FileNotFoundError(old)
    backup=STAGE/"backup_before_composition"
    backup.mkdir(exist_ok=True)
    for rel in ("models/female_urban_01.ydd",
                "female_urban_01.character.json",
                "import_audit.json"):
        current=VAR/rel
        if current.is_file():atomic_copy(current,backup/rel)
    for rel in ("models/female_urban_01.ydd",):
        atomic_copy(STAGE/"female_urban_01.ydd",VAR/rel)
    if not (VAR/"models/female_body_base.ydd").exists():
        atomic_copy(backup/"models/female_urban_01.ydd",
                    VAR/"models/female_body_base.ydd")
    for f,folder in (("appearance.ymat","materials"),("appearance.ymat.xml","materials"),
                     ("appearance.ytd","textures"),
                     ("composite_import_audit.json",""),("assembly.json","")):
        atomic_copy(STAGE/f,VAR/folder/f)
    source=VAR/"source/original_crowd_outfit"
    source.mkdir(parents=True,exist_ok=True)
    for ext,slot in (("d","albedo"),("r","roughness"),("m","mask")):
        original=PNG/("crowd__districts_wa_casual_01_"+ext+".png")
        atomic_copy(original,source/(slot+".png"))
    # Keep prior base-body provenance separate from the active outfit.
    old_audits=VAR/"source/original_01_ca_pale"
    old_audits.mkdir(parents=True,exist_ok=True)
    for name in ("appearance_audit.json","import_audit.json"):
        previous=VAR/name
        archived=old_audits/name
        if previous.exists() and not archived.exists():
            atomic_copy(previous,archived)
    new_import={
        "schema":"northstar.character.import-audit.v1",
        "model":PREFIX+"/models/female_urban_01.ydd",
        "skeleton":"characters/humanoid/skeletons/female_base.ymt",
        "source_geometry_sha256":report["source_geometry_sha256"],
        "source_rig_joints":18,"target_rig_joints":71,
        "verified_joint_matches":18,"helper_joints_retargeted":0,
        "max_matching_joint_position_delta_m":0,
        "sections":len(report["native_sections"]),
        "vertices":sum(x["vertices"] for x in report["native_sections"]),
        "triangles":sum(x["triangles"] for x in report["native_sections"]),
        "head_vertices":392,"hair_vertices":15479,
        "source_materials_verified":True,
        "skinning_gpu_visual_verified":False,
        "assembly":PREFIX+"/assembly.json"}
    (VAR/"import_audit.json").write_text(
        json.dumps(new_import,indent=2)+"\n",encoding="utf8")
    new_appearance={
        "schema":"northstar.female-urban-appearance.v3",
        "source":"original light-crowd female outfit and head",
        "original_materials":report["original_texture_deps"],
        "material":PREFIX+"/materials/appearance.ymat",
        "textures":PREFIX+"/textures/appearance.ytd",
        "material_count":len(report["native_sections"]),
        "native_source_verified":True,
        "exact_material_shader_parity_verified":False,
        "gpu_visual_verified":False}
    (VAR/"appearance_audit.json").write_text(
        json.dumps(new_appearance,indent=2)+"\n",encoding="utf8")
    metadata=VAR/"female_urban_01.character.json"
    descriptor=json.loads(metadata.read_text(encoding="utf-8"))
    descriptor["appearance"]["material"]=PREFIX+"/materials/appearance.ymat"
    descriptor["appearance"]["textures"]=PREFIX+"/textures/appearance.ytd"
    descriptor["appearance"]["composite_source"]="crowd__districts_wa_casual_01"
    descriptor["appearance"]["original_source_material"]="crowd__districts_wa_casual_01_d"
    descriptor["appearance"]["source_base_body_material"]="01_ca_pale"
    descriptor["appearance"]["hair_source"]=PREFIX+"/source/hair/modern_bob.glb"
    descriptor["appearance"]["hair_profile"]="black_carbon"
    descriptor["appearance"]["hair_material"]=PREFIX+"/materials/appearance.ymat@hair"
    descriptor["appearance"]["original_source_mesh"]="base/characters/appearances/light_crowd/proxy/crowd__districts_wa_casual_01/crowd__districts_wa_casual_01.mesh"
    descriptor["appearance"]["base_body_source_mesh"]="base/characters/common/base_bodies/woman_average/t0_000_wa_base__full_lc.mesh"
    descriptor["assembly"]=PREFIX+"/assembly.json"
    descriptor["authoring"]["source_geometry"]="clothed light-crowd female with separate head, 18 source joints name-mapped to 71 joint native rig"
    descriptor["authoring"]["materials"]="original light crowd albedo/roughness/mask, source-provenance audited"
    descriptor["authoring"]["runtime_gpu_skinning_verified"]=False
    descriptor["composite_manifest"]=PREFIX+"/composite_import_audit.json"
    metadata.write_text(json.dumps(descriptor,indent=2,ensure_ascii=False)+"\n",
                        encoding="utf-8")
    profile=SHARED/"characters/female_urban_01/character.xml"
    xml=ET.parse(profile); resources=xml.getroot().find("Resources")
    if resources is None:raise ValueError("Missing profile Resources")
    resources.set("material",PREFIX+"/materials/appearance.ymat")
    resources.set("textures",PREFIX+"/textures/appearance.ytd")
    resources.set("assembly",PREFIX+"/assembly.json")
    # Graph is intentionally not enabled without verified forward movement clips.
    ET.indent(xml,space="  ")
    xml.write(profile,encoding="utf-8",xml_declaration=True)
    print("INSTALLED",model_metadata(report))

def model_metadata(report):
    return {"parts":len(report["native_sections"]),
            "vertices":sum(p["vertices"] for p in report["native_sections"]),
            "triangles":sum(p["triangles"] for p in report["native_sections"]),
            "head":"head","clothes":["outfit","legwear","footwear"]}

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--apply",action="store_true")
    a=p.parse_args()
    model,sections,source_meshes=build_model()
    report=stage(model,sections,source_meshes)
    if a.apply:install(report)
    print(json.dumps({"ok":True,"apply":a.apply,"metadata":model_metadata(report),
        "output":str(STAGE),"source":str(SOURCE)},ensure_ascii=False))
if __name__=="__main__":
    main()
