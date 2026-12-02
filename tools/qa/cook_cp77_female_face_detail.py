#!/usr/bin/env python3
"""Cook original female LOD1 faces with matching eye, lash and oral meshes.

The 71-joint locomotion rig is retained; unmatched facial bones are bound
to Head. Eye wetness geometry is deliberately omitted until a suitable
transparent eye shader exists. No RED4 facial animation or shader parity.
"""
from pathlib import Path
import json,hashlib,xml.etree.ElementTree as ET,subprocess
from tools.qa import cook_character_wardrobe as w
from tools.qa import build_female_urban_hd as hd
from tools.qa import build_cp77_distinct_hd_npcs as mat
from tools.qa.cook_cp77_male_diversity import mesh_part,YTD
from tools.qa.build_cp77_male_urban import exact,doc
SRC=w.ROOT.parent/"TMP/CP77FemaleDiversity"
STAGE=SRC/"native"
PREFIX="characters/wardrobe/materials/female_face_detail"
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
    STAGE.mkdir(exist_ok=True)
    basis,rig,parts=w.read("characters/wardrobe/Head/female_urban_01_head.ydd")
    neck=[p for p in parts if p[0].startswith("neck")]
    assert len(neck)==1
    hd.RIG=w.SH/"characters/humanoid/skeletons/female_base.ymt"
    _,native,world=hd.target_skeleton()
    maps={}
    def source(key,stem,linear=False,normal=False):
        f=exact(SRC/"raw",stem+".png")
        if normal:
            p=STAGE/(key+".png");mat.source_normal(f,p);f=p
        maps[key]=(f,linear)
    source("young_skin","h0_000_wa_c__basehead_d02")
    source("middle_skin","h0_000_wa_c__basehead_d01")
    source("skin_roughness","h0_000_wa_c__basehead_rm01",True)
    source("young_normal","h0_009_wa_c__young_n01",True,True)
    source("middle_normal","h0_021_wa_c__middle_n01",True,True)
    source("green_iris","he_000_base_d03")
    source("hazel_iris","he_000_base_d04")
    source("oral_color","ht_001_ma_teeth_d01")
    source("oral_normal","ht_001_ma_teeth_n01",True,True)
    source("oral_roughness","ht_001_ma_teeth_rm01",True)
    lashsrc=exact(SRC/"raw","eyelashes_d01.png")
    # Exact authored grayscale strand coverage is moved to alpha.
    mask=STAGE/"lashes.png"
    mat.run([mat.MAGICK,"-size","512x512","xc:#161311",lashsrc,"-alpha","off","-compose","CopyOpacity","-composite","-define","png:color-type=6",mask])
    maps["lashes"]=(mask,False)
    root=ET.Element("YmatMaterialLibrary",version="2",schema="northstarcpp.ymat.material_library.v2")
    def material(name,refs,roughness=None,masked=False):
        m=ET.SubElement(root,"Material",name=name,shader="pbr.skin" if name.startswith("skin_") else "pbr.eye" if name.startswith("eye_") else "pbr.default")
        ET.SubElement(m,"Surface",blend="masked" if masked else "opaque",two_sided="true" if masked else "false",alpha_cutoff=".20" if masked else "0")
        tex=ET.SubElement(m,"Textures")
        for channel,key in refs.items():ET.SubElement(tex,"Texture",slot=channel,ref=PREFIX+"/appearance.ytd@"+key)
        if roughness is None and "roughness" in refs:roughness=1.0
        p=ET.SubElement(m,"Params")
        for k,t,v in [("base_color","color","1,1,1,1"),("metallic","float","0")]+([("roughness","float",str(roughness))] if roughness is not None else []):
            ET.SubElement(p,"Param",name=k,type=t,value=v)
        return PREFIX+"/appearance.ymat@"+name
    skin={slug:material("skin_"+slug,{"base_color":slug+"_skin","normal":slug+"_normal","roughness":"skin_roughness"}) for slug in ("young","middle")}
    iris={slug:material("eye_"+slug,{"base_color":key},.24) for slug,key in [("young","green_iris"),("middle","hazel_iris")]}
    lash=material("lashes",{"base_color":"lashes"},.65,True)
    oral=material("oral",{"base_color":"oral_color","normal":"oral_normal","roughness":"oral_roughness"})
    pending=[]
    for slug,num,appearance in [("young","009","skin_c_nomakeup"),("middle","021","01_ca_pale")]:
        stems=["h0_"+num+"_wa_c__"+slug,"he_"+num+"_wa_c__"+slug,"ht_"+num+"_wa_c__"+slug]
        files=[exact(SRC/"raw",s+".glb") for s in stems]
        meshes=[exact(SRC,s+".mesh") for s in stems]
        meta=[doc(exact(SRC,s+".mesh.json")) for s in stems]
        def slots(m,n):
            a=next(a["Data"] for a in m["appearances"] if a["Data"]["name"]["$value"]==n)
            return [x["$value"] for x in a["chunkMaterials"]]
        assert slots(meta[0],appearance)[0]==appearance
        eyes=slots(meta[1],"default")
        assert eyes[0]=="eye_mat_color" and "Wetness" in eyes[1] and "eyelashes" in eyes[2]
        # Preserve all source skin sections; eyes and eyelashes come from
        # the matching he_ model, never a generic sphere.
        skinroles=("face_"+slug,"face_"+slug+"_detail") if slug=="young" else ("face_"+slug,)
        face=hd.read_source_glb(files[0],skinroles,native,world)
        def head_mapper(node,path,native,world):return native["Head"]
        he=hd.read_source_glb(files[1],("face_eyes","face_wetness","face_eyelashes"),native,world,extra_joint_mapper=head_mapper)
        ht=hd.read_source_glb(files[2],("face_oral",),native,world,extra_joint_mapper=head_mapper)
        selected=[mesh_part(m,skin[slug]) for m in face]+[mesh_part(he[0],iris[slug]),mesh_part(he[2],lash),mesh_part(ht[0],oral)]+neck
        pending.append((slug,selected,meshes,files,appearance,eyes,he[1]))
    ET.indent(root);xml=STAGE/"appearance.ymat.xml";xml.write_bytes(ET.tostring(root,encoding="utf8",xml_declaration=True))
    ym=STAGE/"appearance.ymat";yt=STAGE/"appearance.ytd"
    mat.run([mat.YMAT,"pack","--input",xml,"--output",ym,"--force"]);mat.run([mat.YMAT,"verify","--input",ym])
    cmd=[YTD,"pack"]
    for k,(p,linear) in maps.items():cmd+=["--texture",k+"="+str(p)]
    for k,(p,linear) in maps.items():
        if linear:cmd+=["--linear-entry",k]
    mat.run(cmd+["--output",yt],timeout=100);mat.run([YTD,"validate","--input",yt])
    for f in (xml,ym,yt):mat.install(f,w.SH/PREFIX/f.name)
    items=[]
    for slug,selected,meshes,files,appearance,eyes,wet in pending:
        item=w.emit("female_head_"+slug+"_detail","Head",selected,basis,rig,[str(p.relative_to(SRC)) for p in meshes],candidate=True,
          sourceLOD="LOD1",sourceAppearance=appearance,sourceEyeAppearance="default",sourceEyeMaterials=eyes[:3],
          originalSources=[dict(mesh=p.name,meshSha256=sha(p),glbSha256=sha(f)) for p,f in zip(meshes,files)],
          omittedWetnessVertices=len(wet.vertices),facialRigParity=False,materialApproximation="source skin/eye/oral PBR, original lash coverage; no wetness/SSS")
        items.append(item)
    w.save(PREFIX+"/import.json",(json.dumps(dict(schema="northstar.wardrobe.female_face_detail.v1",items=items,red4ShaderParity=False,visualCombinationApproval=False),indent=2)+"\n").encode())
    print("FEMALE_FACE_DETAIL_PASS",[(x["id"],x["vertices"],x["triangles"],x["sections"]) for x in items])
if __name__=="__main__":main()
