#!/usr/bin/env python3
"""Preserve original ocular wetness geometry, in isolated QA assets only."""
from pathlib import Path
import json,hashlib,xml.etree.ElementTree as ET
from tools.qa import cook_character_wardrobe as w
from tools.qa import build_female_urban_hd as hd
from tools.qa import build_cp77_distinct_hd_npcs as mat
from tools.qa.cook_cp77_male_diversity import mesh_part
from tools.qa.build_cp77_male_urban import exact,doc
SRC=w.ROOT.parent/"TMP/CP77FemaleDiversity"
PREFIX="characters/wardrobe/materials/eye_wetness_qa"
def main():
    stage=SRC/"native_wetness";stage.mkdir(exist_ok=True)
    root=ET.Element("YmatMaterialLibrary",version="2",schema="northstarcpp.ymat.material_library.v2")
    m=ET.SubElement(root,"Material",name="wetness",shader="pbr.eye_wetness")
    ET.SubElement(m,"Surface",blend="alpha",two_sided="true",alpha_cutoff="0")
    p=ET.SubElement(m,"Params")
    for k,t,v in [("base_color","color","1,1,1,1"),("roughness","float",".12"),("metallic","float","0")]:
        ET.SubElement(p,"Param",name=k,type=t,value=v)
    ET.indent(root);xp=stage/"wetness.ymat.xml";yp=stage/"wetness.ymat"
    xp.write_bytes(ET.tostring(root,encoding="utf8",xml_declaration=True))
    mat.run([mat.YMAT,"pack","--input",xp,"--output",yp,"--force"]);mat.run([mat.YMAT,"verify","--input",yp])
    for f in (xp,yp):mat.install(f,w.SH/PREFIX/f.name)
    hd.RIG=w.SH/"characters/humanoid/skeletons/female_base.ymt"
    _,native,world=hd.target_skeleton()
    items=[]
    for slug,num in [("young","009"),("middle","021")]:
        stem="he_"+num+"_wa_c__"+slug
        glb=exact(SRC/"raw",stem+".glb");mesh=exact(SRC,stem+".mesh")
        j=doc(exact(SRC,stem+".mesh.json"))
        slots=next(a["Data"]["chunkMaterials"] for a in j["appearances"] if a["Data"]["name"]["$value"]=="default")
        assert "Wetness" in slots[1]["$value"]
        def head_mapper(node,path,native,world):return native["Head"]
        he=hd.read_source_glb(glb,("face_eyes","face_wetness","face_eyelashes"),native,world,extra_joint_mapper=head_mapper)
        basis,rig,parts=w.read("characters/wardrobe/Head/female_head_"+slug+"_detail.ydd")
        assert not any("wetness" in p[0] for p in parts)
        shell=mesh_part(he[1],PREFIX+"/wetness.ymat@wetness")
        item=w.emit("female_head_"+slug+"_wetness","WetnessQA",parts+[shell],basis,rig,[str(mesh.relative_to(SRC))],candidate=True,
          originalShellSha256=hashlib.sha256(mesh.read_bytes()).hexdigest(),
          wetnessVertices=shell[2],wetnessTriangles=shell[3]//3,sourceMaterial=slots[1]["$value"],
          provider="D3D11 experimental",refraction=False,automaticAdmission=False)
        items.append(item)
    w.save(PREFIX+"/import.json",(json.dumps(dict(schema="northstar.wardrobe.eye_wetness_qa.v1",items=items,automaticAdmission=False),indent=2)+"\n").encode())
    print("EYE_WETNESS_COOK_PASS",[(x["id"],x["wetnessVertices"],x["wetnessTriangles"]) for x in items])
if __name__=="__main__":main()
