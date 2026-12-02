#!/usr/bin/env python3
"""Source-backed original female hair geometry, LOD1, black-carbon profile.
The RED4 hair dynamics are not preserved on the 71-joint locomotion rig.
The shared HP-baked cards material is reused rather than duplicating its texture.
"""
from pathlib import Path
import json,hashlib,subprocess,xml.etree.ElementTree as ET
from tools.qa import cook_character_wardrobe as w
from tools.qa import build_female_urban_hd as hd
from tools.qa import build_cp77_distinct_hd_npcs as mat
from tools.qa import cook_cp77_male_hair as hair
from tools.qa.cook_cp77_male_diversity import mesh_part,YTD
from tools.qa.build_cp77_male_urban import exact,doc
SRC=w.ROOT.parent/"TMP/CP77FemaleDiversity/hair_candidates"
STAGE=SRC/"native"
PREFIX="characters/wardrobe/materials/female_hair_detail"
CARDS="characters/wardrobe/materials/male_diversity/appearance.ymat@cards_black_carbon"
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
    STAGE.mkdir(exist_ok=True)
    hd.RIG=w.SH/"characters/humanoid/skeletons/female_base.ymt"
    _,native,world=hd.target_skeleton()
    basis,rig,_=w.read("characters/wardrobe/Hair/female_casual_02_hair.ydd")
    assert (w.SH/CARDS.split("@")[0]).exists()
    n=1024
    def gray(stem):
        p=exact(SRC/"raw",stem+".png")
        data=subprocess.check_output([str(mat.MAGICK),str(p),"-channel","R","-separate","+channel","-resize",f"{n}x{n}!","-depth","8","gray:-"])
        assert len(data)==n*n
        return data
    a=gray("hh_028_wa__corpo_bun_cap_mask")
    d=gray("hh_028_wa__corpo_bun_cap_d02")
    gradient=exact(w.ROOT.parent/"TMP/CP77MalePopulation/hair_profile_variations/png","hh_cap_grad__black_carbon.png")
    ramp=subprocess.check_output([str(mat.MAGICK),str(gradient),"-resize","256x1!","-alpha","off","-depth","8","rgb:-"])
    assert len(ramp)==768
    pixels=bytearray(n*n*4)
    for i,(v,alpha) in enumerate(zip(d,a)):pixels[i*4:i*4+4]=ramp[v*3:v*3+3]+bytes([alpha])
    png=STAGE/"cap.png";hair.png(png,n,pixels)
    root=ET.Element("YmatMaterialLibrary",version="2",schema="northstarcpp.ymat.material_library.v2")
    m=ET.SubElement(root,"Material",name="corpo_bun_cap",shader="pbr.default")
    ET.SubElement(m,"Surface",blend="masked",two_sided="true",alpha_cutoff=".20")
    tex=ET.SubElement(m,"Textures");ET.SubElement(tex,"Texture",slot="base_color",ref=PREFIX+"/hair.ytd@cap")
    params=ET.SubElement(m,"Params")
    for k,t,v in [("base_color","color","1,1,1,1"),("roughness","float",".42"),("metallic","float","0")]:ET.SubElement(params,"Param",name=k,type=t,value=v)
    ET.indent(root);xp=STAGE/"hair.ymat.xml";yp=STAGE/"hair.ymat";yt=STAGE/"hair.ytd"
    xp.write_bytes(ET.tostring(root,encoding="utf8",xml_declaration=True))
    mat.run([mat.YMAT,"pack","--input",xp,"--output",yp,"--force"]);mat.run([mat.YMAT,"verify","--input",yp])
    mat.run([YTD,"pack","--texture","cap="+str(png),"--output",yt]);mat.run([YTD,"validate","--input",yt])
    for f in (xp,yp,yt):mat.install(f,w.SH/PREFIX/f.name)
    items=[]
    for slug,stem,roles in [("corpo_bun","hh_028_wa__corpo_bun",("hair_corpo_bun_cards","hair_corpo_bun_cap")),("dual_braids","hh_048_wa__dual_braids",("hair_dual_braids_cards",))]:
        mesh=exact(SRC,stem+".mesh");glb=exact(SRC/"raw",stem+".glb");j=doc(exact(SRC,stem+".mesh.json"))
        appearance=next(x["Data"] for x in j["appearances"] if x["Data"]["name"]["$value"]=="black_carbon")
        slots=[x["$value"] for x in appearance["chunkMaterials"]]
        assert slots[:len(roles)]==(["black_carbon_cards","black_carbon_cap"] if len(roles)==2 else ["black_carbon_cards"])
        meshes=hd.read_source_glb(glb,roles,native,world)
        assert len(meshes)==len(roles)
        parts=[mesh_part(p,CARDS if i==0 else PREFIX+"/hair.ymat@corpo_bun_cap") for i,p in enumerate(meshes)]
        item=w.emit("female_hair_"+slug,"Hair",parts,basis,rig,[str(mesh.relative_to(SRC))],candidate=True,
            hairFit="unknown",sourceLOD="LOD1",hairProfile="black_carbon",sourceMeshSha256=sha(mesh),sourceGlbSha256=sha(glb),
            sourceAppearance=slots[:len(roles)],materialApproximation="source HP baked PBR; shared original strand atlas",
            originalDynamicsPreserved=False,mappedExtraWeight=[p.notes["mapped_extra_weight_per_vertex"] for p in meshes])
        items.append(item)
    w.save(PREFIX+"/import.json",(json.dumps(dict(schema="northstar.wardrobe.female_hair_detail.v1",items=items,visualCombinationApproval=False,red4ShaderParity=False),indent=2)+"\n").encode())
    print("FEMALE_HAIR_DETAIL_PASS",[(x["id"],x["vertices"],x["triangles"]) for x in items])
if __name__=="__main__":main()
