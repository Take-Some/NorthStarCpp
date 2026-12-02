#!/usr/bin/env python3
"""Cook the first clothed male RED4 candidate; no automatic population admission."""
from __future__ import annotations
import argparse,hashlib,json,math,os,shutil,sys,xml.etree.ElementTree as ET
from pathlib import Path
from tools.qa import build_female_urban_hd as hd
from tools.qa import build_cp77_distinct_hd_npcs as mat
ROOT=hd.ROOT; SH=hd.SHARED; SRC=ROOT.parent/"TMP/CP77MalePopulation"
RAW=SRC/"raw"; W=mat.WORK; STAGE=SRC/"native_male_urban_01"
NAME="male_urban_01"; PREFIX="characters/humanoid/variants/"+NAME
RIG=SH/"characters/humanoid/skeletons/male_base.ymt"
YTD=ROOT.parent/"Tools/toolbelt/first_party/northstar/ytd_packer/bin/northstar-ytd-packer.exe"
SOURCES={"head":"h0_000_pma_c__basehead","skin":"t0_000_ma_base__full_hql","shirt":"t1_019_ma_tshirt__short","pants":"l1_003_ma_pants__jeans","boots":"s1_066_ma_boot__bovver"}
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def doc(p):return json.loads(p.read_text("utf-8-sig"))["Data"]["RootChunk"]
def exact(folder,name):
    candidates=list(folder.rglob(name))
    if not candidates:raise FileNotFoundError(name)
    hashes={sha(p) for p in candidates}
    if len(hashes)!=1:raise ValueError("Ambiguous source "+name)
    return candidates[0]
def subset(mesh,name,predicate):
    ids=[]; remap={}; vertices=[]
    for i in range(0,len(mesh.indices),3):
        tri=mesh.indices[i:i+3]
        if not predicate([mesh.vertices[j][0] for j in tri]):continue
        for j in tri:
            if j not in remap:remap[j]=len(vertices);vertices.append(mesh.vertices[j])
            ids.append(remap[j])
    if not ids:raise ValueError("No exposed skin "+name)
    return hd.Mesh(name,"skin",vertices,ids,{**mesh.notes,"coverage":"candidate anatomical triangle filter; not original chunkMask"})
def male_extra_joint(node,path,native,world):
    # The RED4 exporter flattens mesh bones. Names retain anatomical
    # provenance; mapping a calf helper to Hips is never valid.
    name=node.get("name","")
    side="Left" if name.startswith("l_") else "Right" if name.startswith("r_") else ""
    key=name.lower()
    if not side:return None
    if any(t in key for t in ("_calf_","_lowleg_","_knee_")): target=side+"Leg"
    elif any(t in key for t in ("_thigh_","_leg_back_","_leg_groin_")):target=side+"UpLeg"
    elif "_leg_buttock_" in key:target="Hips"
    elif any(t in key for t in ("_biceps_","_triceps_","_shl_","_deltoid_","_elbow_bend_","_elbow_back_")):target=side+"Arm"
    elif "_wrist_" in key:target=side+"Hand"
    elif any(t in key for t in ("_chest_front_","_latissimus","_scapula_")):target="Spine3"
    elif "_sternocleidomastoid_" in key:target="Neck"
    elif "_butterfly_" in key:target=side+"Shoulder"
    else:return None
    return native[target]

def smooth_garment_weights(mesh,passes=4,alpha=.45):
    # Weld only position-equivalent vertices within a source section.
    # Keep geometry/indices/UV unchanged and do not blend across disconnected
    # surfaces except coincident seam duplicates. This is an opt-in fallback,
    # not the original RED4 muscle solver.
    keys={}; groups=[]; ids=[]
    for v in mesh.vertices:
        key=tuple(round(x,5) for x in v[0])
        if key not in keys:keys[key]=len(groups);groups.append([])
        i=keys[key];groups[i].append(len(ids));ids.append(i)
    adjacency=[set() for _ in groups]
    for i in range(0,len(mesh.indices),3):
        t=[ids[j] for j in mesh.indices[i:i+3]]
        for x,y in ((t[0],t[1]),(t[1],t[2]),(t[2],t[0])):
            if x!=y:adjacency[x].add(y);adjacency[y].add(x)
    weights=[]
    for g in groups:
        d={}
        for i in g:
            v=mesh.vertices[i]
            for j,w in zip(v[3],v[4]):
                if w>0:d[j]=d.get(j,0.)+w/len(g)
        weights.append(d)
    for _ in range(passes):
        out=[]
        for i,w in enumerate(weights):
            if not adjacency[i]:out.append(w);continue
            n=sorted(adjacency[i]);d={j:v*(1-alpha) for j,v in w.items()}
            for k in n:
                for j,v in weights[k].items():d[j]=d.get(j,0.)+alpha*v/len(n)
            top=sorted(d.items(),key=lambda e:(-e[1],e[0]))[:8]
            total=sum(v for j,v in top);out.append({j:v/total for j,v in top if v>0})
        weights=out
    for i,v in enumerate(mesh.vertices):
        top=sorted(weights[ids[i]].items(),key=lambda e:(-e[1],e[0]))
        joints=[j for j,w in top]+[0]*(8-len(top));ws=[w for j,w in top]+[0.]*(8-len(top))
        mesh.vertices[i]=(v[0],v[1],v[2],joints,ws)
    mesh.notes["weight_smoothing"]={"passes":passes,"alpha":alpha,"welded_vertices":len(groups)}

def main():
    global NAME,PREFIX,RIG,STAGE
    ap=argparse.ArgumentParser();ap.add_argument("--apply",action="store_true");ap.add_argument("--smooth",action="store_true");ap.add_argument("--deformation",action="store_true");ap.add_argument("--drivers",action="store_true");ap.add_argument("--coverage",action="store_true");a=ap.parse_args()
    if a.coverage:a.drivers=True
    if a.drivers:a.deformation=True
    if a.deformation:
        if a.smooth:raise ValueError("Extended source weights must not be smoothed")
        NAME="male_urban_01_coverage" if a.coverage else "male_urban_01_deformation_driven" if a.drivers else "male_urban_01_deformation"
        PREFIX="characters/humanoid/variants/"+NAME
        RIG=SH/"characters/humanoid/skeletons"/("male_base_deformation_driven.ymt" if a.drivers else "male_base_deformation.ymt")
        STAGE=SRC/("native_"+NAME)
    STAGE.mkdir(parents=True,exist_ok=True); images=STAGE/"png";images.mkdir(exist_ok=True)
    hd.RIG=RIG;hd.PREFIX=PREFIX;hd.MATERIAL_BASE=PREFIX+"/materials/appearance.ymat@"
    _,native,world=hd.target_skeleton(187 if a.deformation else 71)
    if a.coverage:SOURCES["shirt"]="t1_037_ma_tshirt__basic_tshirt"
    meshes=[]; source_info={}
    for kind,stem in SOURCES.items():
        glb=RAW/(stem+".glb"); meta=exact(SRC/"base",stem+".mesh.json"); original=exact(SRC/"base",stem+".mesh")
        j,_=hd.read_glb(glb)
        roles=tuple(kind+"_"+str(i) for i in range(len(j["meshes"])))
        parts=hd.read_source_glb(glb,roles,native,world,extra_joint_mapper=male_extra_joint,bind_tolerance=.003 if a.deformation else .001)
        source_info[kind]={"mesh":str(original.relative_to(SRC)),"mesh_sha256":sha(original),"glb_sha256":sha(glb),"source_joint_count":len(j["skins"][0]["joints"])}
        if kind=="skin":
            if len(parts)!=11:raise ValueError("Unexpected male body anatomy")
            # Keep only exposed neck, waist, lower arms, hands. No full body
            # under opaque garments and no genital geometry in clothed NPC.
            meshes.append(subset(parts[1],"neck_skinned",lambda t:all(p[1]>=1.42 for p in t)))
            if not a.coverage:
                meshes.append(subset(parts[2],"upper_exposed_skin_waist",lambda t:all(1.04<=p[1]<=1.17 for p in t)))
            meshes.append(subset(parts[8],"upper_exposed_skin_arm",lambda t:all(abs(p[0])>=.27 for p in t)))
            for i in (9,10):
                meshes.append(hd.Mesh("upper_exposed_skin_"+str(i),"skin",parts[i].vertices,parts[i].indices,parts[i].notes))
        elif kind=="boots":
            # Section 3 is an unresolved decal shader, not a second boot surface.
            for p in parts[:3]:p.name="footwear_"+p.name;p.slot="boots";meshes.append(p)
        else:
            for p in parts:p.slot=kind;p.name={"head":"head_","shirt":"shirt_","pants":"pants_"}[kind]+p.name;meshes.append(p)
    # Use source maps for skin; source fabric layer + global normal for clothes.
    maps={}
    def add(role,channel,source,normal=False):
        target=images/(role+"_"+channel+".png")
        if normal:mat.source_normal(source,target)
        else:
            if not target.exists():shutil.copy2(source,target)
        maps[(role,channel)]=target
    for role,entries in {"head":{"albedo":"h0_000_pma_c__basehead_d01","normal":"h0_000_pma_c__basehead_n01","roughness":"h0_001_ma_c__basehead_rm01"},"skin":{"albedo":"t0_000_ma__c_base_d03","normal":"t0_000_ma__c_base_n03","roughness":"t0_000_ma__c_base_rm03"}}.items():
        for channel,stem in entries.items():add(role,channel,RAW/(stem+".png"),channel=="normal")
    setups=json.loads((W/"source_setup_layers.json").read_text("utf8"))
    pants=doc(exact(SRC/"base","ml_l1_003_ma_pants__jeans.mlsetup.json"))["layers"][0]
    plans={"shirt":(setups["ml_t1_019_wa_tshirt__short"][0],"t1_019_wa_tshirt__short_n01.png"),
           "boots":(setups["ml_s1_066_ma_boot__bovver"][0],"s1_066_ma_boot__bovver_n01.png"),
           "pants":({"material":pants["material"]["DepotPath"]["$value"],"tile":pants["matTile"],"colorScale":pants["colorScale"]["$value"]},"l1_003_ma_pants__jeans_n01.png")}
    if a.coverage:
        layer=doc(exact(SRC/"base","ml_t1_037_black_gold.mlsetup.json"))["layers"][0]
        plans["shirt"]=({"material":layer["material"]["DepotPath"]["$value"],"tile":layer["matTile"],"colorScale":layer["colorScale"]["$value"]},"t1_037_ma_tshirt__basic_tshirt_n01.png")
        source_info["shirt"]["mlsetup"]="ml_t1_037_black_gold.mlsetup"
        source_info["shirt"]["mlsetup_sha256"]=sha(exact(SRC/"base","ml_t1_037_black_gold.mlsetup"))
    for role,(layer,normal) in plans.items():
        stem=Path(layer["material"]).name+".json"
        p=W/"templates_json"/stem
        if not p.exists():p=exact(W/"extracted_varied",stem)
        t=doc(p)
        tint=next(x["v"]["Elements"] for x in t["overrides"]["colorScale"] if x["n"]["$value"]==layer["colorScale"])
        for field,channel in (("colorTexture","albedo"),("roughnessTexture","roughness")):
            depot=t[field]["DepotPath"]["$value"]
            try:source=mat.resolve_png(W/"template_texture_png",depot)
            except FileNotFoundError:source=mat.resolve_png(W/"extracted_varied",depot)
            target=images/(role+"_"+channel+".png")
            mat.tile(source,target,1024,float(layer["tile"]),tint if channel=="albedo" else None)
            maps[(role,channel)]=target
        source=RAW/normal
        if not source.exists():source=exact(W/"dependencies_textures_raw",normal)
        add(role,"normal",source,True)
    ymat=ET.Element("YmatMaterialLibrary",version="2",schema="northstarcpp.ymat.material_library.v2")
    for role in SOURCES:
        m=ET.SubElement(ymat,"Material",name=role,shader="pbr.default")
        ET.SubElement(m,"Surface",blend="opaque",two_sided="false",alpha_cutoff="0")
        tex=ET.SubElement(m,"Textures")
        for channel in ("albedo","normal","roughness"):
            ET.SubElement(tex,"Texture",slot="base_color" if channel=="albedo" else channel,ref=PREFIX+"/textures/appearance.ytd@"+role+"_"+channel)
        params=ET.SubElement(m,"Params")
        ET.SubElement(params,"Param",name="base_color",type="color",value="1,1,1,1")
        ET.SubElement(params,"Param",name="metallic",type="float",value="0")
    ET.indent(ymat,space="  ")
    xml=STAGE/"appearance.ymat.xml";xml.write_bytes(ET.tostring(ymat,encoding="utf8",xml_declaration=True))
    ym=STAGE/"appearance.ymat";yt=STAGE/"appearance.ytd"
    mat.run([mat.YMAT,"pack","--input",xml,"--output",ym,"--force"])
    mat.run([mat.YMAT,"verify","--input",ym])
    cmd=[YTD,"pack"]
    for (role,channel),p in sorted(maps.items()):cmd+=["--texture",role+"_"+channel+"="+str(p)]
    for role,channel in sorted(maps):
        if channel!="albedo":cmd+=["--linear-entry",role+"_"+channel]
    cmd+=["--output",yt];mat.run(cmd,timeout=120);mat.run([YTD,"validate","--input",yt])
    if a.smooth:
        for mesh in meshes:
            if mesh.slot in ("shirt","pants","boots"):smooth_garment_weights(mesh)
    model,parts=hd.pack(meshes,NAME,joint_count=len(native))
    md=STAGE/(NAME+".ydd");md.write_bytes(model)
    report={"schema":"northstar.character.assembly.v1","id":NAME,"quality":"source-backed-male-candidate","runtimeModel":PREFIX+"/models/"+NAME+".ydd","skeleton":"characters/humanoid/skeletons/"+RIG.name,"nativeJointCount":len(native),"parts":parts,"materialLibrary":PREFIX+"/materials/appearance.ymat","textureDictionary":PREFIX+"/textures/appearance.ytd","animationCatalog":"characters/humanoid/male_base/animations/animations.xml","source":source_info,"vertex_count":sum(p["vertices"] for p in parts),"triangle_count":sum(p["triangles"] for p in parts),"full_mlmask_parity":False,"facial_rig_preserved":False,"coverage_gpu_verified":False,"omitted_sections":["boots source decal section 3"],"population_admitted":False,"helper_mapping":("source body hierarchy; experimental affine secondary drivers; facial extras projected" if a.drivers else "source body deformation hierarchy; facial extras projected; no corrective solver") if a.deformation else "explicit anatomical helper projection; other unmapped joints use existing fallback"}
    out=STAGE/"assembly.json";out.write_text(json.dumps(report,indent=2)+"\n",encoding="utf8")
    if a.apply:
        targets=[(md,"models/"+NAME+".ydd"),(RIG,"models/"+NAME+".skeleton.ymt"),(ym,"materials/appearance.ymat"),(xml,"materials/appearance.ymat.xml"),(yt,"textures/appearance.ytd"),(out,"assembly.json")]
        for src,rel in targets:mat.install(src,SH/PREFIX/rel)
    print("MALE CANDIDATE",report["vertex_count"],"vertices",report["triangle_count"],"triangles",len(parts),"sections",len(maps),"textures", "installed",a.apply)
if __name__=="__main__":main()
