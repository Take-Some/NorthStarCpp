#!/usr/bin/env python3
"""Cook exact RED4 hair-cap albedo/masks, independently of hair card atlases."""
from pathlib import Path
import hashlib,json,subprocess,xml.etree.ElementTree as ET
from tools.qa import cook_character_wardrobe as w
from tools.qa import build_cp77_distinct_hd_npcs as mat
from tools.qa import cook_cp77_male_hair as male
from tools.qa import cook_cp77_mass_wardrobe as source
PREFIX="characters/wardrobe/materials/mass_hair_caps_qa"
STAGE=source.STAGE/"native/hair_caps"
N=512
CAPS={
 "cp77_male_mohawk":"hh_035_ma__mohawk_tall",
 "cp77_male_afrohawk":"hh_142_ma__afrohawk",
 "cp77_female_afrohawk":"hh_142_wa__afrohawk"}
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def ref(node):return node["DepotPath"]["$value"]
def gray(path):
    data=subprocess.check_output([str(mat.MAGICK),str(path),"-channel","R",
        "-separate","+channel","-resize",f"{N}x{N}!","-depth","8","gray:-"],timeout=75)
    if len(data)!=N*N:raise ValueError("Wrong source cap image size: "+str(path))
    return data
def cook():
    STAGE.mkdir(parents=True,exist_ok=True)
    inputs={Path(x["depotPath"]).stem:x["depotPath"] for x in source.source_entries()}
    original_ramp=male.exact(male.DEP/"png","hh_cap_grad__blonde_platinum.png")
    ramp=subprocess.check_output([str(mat.MAGICK),str(original_ramp),"-resize","256x1!",
        "-alpha","off","-depth","8","rgb:-"],timeout=50)
    if len(ramp)!=256*3:raise ValueError("Missing original blonde cap color gradient")
    root=ET.Element("YmatMaterialLibrary",version="2",schema="northstarcpp.ymat.material_library.v2")
    records=[]
    for ident,stem in CAPS.items():
        src=inputs[stem];mesh=source.data(source.xpath(src+".json"))
        if len(mesh["appearances"])<1:raise ValueError("Missing hair appearance "+stem)
        a=mesh["appearances"][0]["Data"]
        materials=[x["$value"] for x in a["chunkMaterials"][:2]]
        if len(materials)!=2 or "_cards" not in materials[0] or "_cap" not in materials[1]:
            raise ValueError("Source cards/cap order ambiguous "+stem+": "+str(materials))
        entry=next(x for x in mesh["materialEntries"] if x["name"]["$value"]==materials[1])
        if entry["isLocalInstance"]:raise ValueError("Expected RED4 external cap material")
        capmi=ref(mesh["externalMaterials"][entry["index"]])
        instance=source.data(source.xpath(capmi+".json"))
        values={k:ref(x) for v in instance["values"] for k,x in v.items()
                if isinstance(x,dict) and x.get("DepotPath")}
        if not {"DiffuseTexture","MaskTexture"}.issubset(values):
            raise ValueError("Incomplete RED4 hair cap diffuse/mask "+stem)
        textures={}
        for role in ("DiffuseTexture","MaskTexture"):
            depot=values[role];dest=STAGE/("source_"+sha(source.xpath(depot))[:20]+".png")
            source.export_texture(depot,dest);textures[role]=(depot,dest)
        diffuse=gray(textures["DiffuseTexture"][1]);mask=gray(textures["MaskTexture"][1])
        pixels=bytearray(N*N*4)
        for i,(v,opacity) in enumerate(zip(diffuse,mask)):
            pixels[i*4:i*4+4]=ramp[v*3:v*3+3]+bytes([opacity])
        key=ident+"_cap";png=STAGE/(key+".png")
        male.png(png,N,pixels)
        m=ET.SubElement(root,"Material",name=key,shader="pbr.default")
        ET.SubElement(m,"Surface",blend="masked",two_sided="true",alpha_cutoff=".20")
        tex=ET.SubElement(m,"Textures")
        ET.SubElement(tex,"Texture",slot="base_color",ref=PREFIX+"/caps.ytd@"+key)
        params=ET.SubElement(m,"Params")
        for n,t,v in (("base_color","color","1,1,1,1"),("roughness","float",".42"),("metallic","float","0")):
            ET.SubElement(params,"Param",name=n,type=t,value=v)
        records.append(dict(id=ident,capMaterial=PREFIX+"/caps.ymat@"+key,
            sourceMesh=src,sourceMaterial=capmi,sourceMaterialSha256=sha(source.xpath(capmi)),
            diffuse=values["DiffuseTexture"],diffuseSha256=sha(source.xpath(values["DiffuseTexture"])),
            mask=values["MaskTexture"],maskSha256=sha(source.xpath(values["MaskTexture"])),
            bakedRgbaSha256=sha(png),originalCard=materials[0],originalCap=materials[1],
            originalCapRigidityPreserved=True,red4ShaderParity=False,runtimeSelectable=False))
        print("CAP_BAKED",ident,flush=True)
    ET.indent(root)
    xml=STAGE/"caps.ymat.xml";ym=STAGE/"caps.ymat";yt=STAGE/"caps.ytd"
    xml.write_bytes(ET.tostring(root,encoding="utf8",xml_declaration=True))
    mat.run([mat.YMAT,"pack","--input",xml,"--output",ym,"--force"])
    mat.run([mat.YMAT,"verify","--input",ym])
    packer=w.ROOT.parent/"Tools/toolbelt/first_party/northstar/ytd_packer/bin/northstar-ytd-packer.exe"
    args=[packer,"pack"]
    for r in records:args+=["--texture",r["id"]+"_cap="+str(STAGE/(r["id"]+"_cap.png"))]
    mat.run(args+["--output",yt],timeout=120)
    mat.run([packer,"validate","--input",yt])
    for f in (xml,ym,yt):mat.install(f,w.SH/PREFIX/f.name)
    w.save(PREFIX+"/catalog.json",(json.dumps({"schema":"northstar.cp77.hair.caps.v1",
       "caps":records,"materialParity":False,"visualAccepted":False},indent=2)+"\n").encode())
    print("CP77_HAIR_CAP_PASS",len(records))
    return {r["id"]:r["capMaterial"] for r in records}
if __name__=="__main__":cook()
