#!/usr/bin/env python3
"""Source-backed PBR material restore; original REDengine shader is not reproduced."""
from pathlib import Path
import hashlib,json,struct,sys,zlib,xml.etree.ElementTree as ET
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.pack_native_ymat import build_ymat
ASSETS=ROOT.parent/"Projects/VehicleSystemsTest/assets"
MODELS=ASSETS/"models/mahir_supron"
MATERIALS=ASSETS/"materials/mahir_supron"
YTD=ASSETS/"textures/vehicles/mahir_supron/supron.ytd"
def sha(blob):return hashlib.sha256(blob).hexdigest()
def meta(p):
    blob=p.read_bytes()
    if blob[:4]!=b"NEF8":raise ValueError("Not NEF8: "+p.name)
    compressed=struct.unpack_from("<Q",blob,16)[0]
    if compressed<1 or compressed>len(blob)-64:raise ValueError("Bad NEF8 size")
    raw=zlib.decompress(blob[-compressed:],-15)
    if raw[:4]!=b"NVRM":raise ValueError("Not NVRM: "+p.name)
    size=struct.unpack_from("<I",raw,8)[0]
    if not 0<size<1048576:raise ValueError("Invalid NVRM metadata size")
    info=json.loads(raw[20:20+size])
    if info.get("schema")!="northstar.model.runtime.v1":raise ValueError("Unknown source metadata")
    return info
def material_xml(slot):
    if not slot.get("name"):raise ValueError("Missing source material slot")
    root=ET.Element("YmatMaterialLibrary",version="2",
      schema="northstarcpp.ymat.material_library.v2")
    mat=ET.SubElement(root,"Material",name=slot["name"],shader="pbr.default")
    shade=slot.get("shading",{})
    blend=slot.get("blend_mode","opaque")
    if blend=="alpha":blend="translucent"  # NVRM alpha glass -> NorthStar transparency
    if blend not in ("opaque","masked","translucent"):raise ValueError("Invalid material blend")
    ET.SubElement(mat,"Surface",blend=blend,two_sided="false",
                  alpha_cutoff=str(shade.get("alpha_cutoff",0.05) if blend=="masked" else 0))
    texroot=ET.SubElement(mat,"Textures")
    refs=[]
    for tex in slot.get("textures",[]):
        ref=tex["asset_ref"]
        if not ref.startswith("textures/vehicles/mahir_supron/supron.ytd@"):
            raise ValueError("Unexpected imported texture "+ref)
        ET.SubElement(texroot,"Texture",slot=tex["role"],ref=ref)
        refs.append(ref)
    if not refs and blend!="translucent":
        raise ValueError("Opaque imported source material missing textures")
    params=ET.SubElement(mat,"Params")
    opacity=float(shade.get("opacity",1))
    if not 0<=opacity<=1:raise ValueError("Invalid source opacity")
    for key,typ,val in (("base_color","color",f"1,1,1,{opacity}"),
       ("normal_scale","float",str(shade.get("normal_strength",1))),
       ("roughness","float",".65"),("metallic","float","0"),
       ("specular_intensity","float",str(shade.get("specular_intensity",.4)))):
        ET.SubElement(params,"Param",name=key,type=typ,value=val)
    ext=ET.SubElement(mat,"Extensions")
    ET.SubElement(ext,"Property",name="shading_model").text="pbr"
    ET.indent(root,space="  ")
    return ET.tostring(root,encoding="utf8",xml_declaration=True)+b"\n",refs
def run():
    if not YTD.is_file() or YTD.read_bytes()[:4]!=b"NEF8":
        raise ValueError("Missing native Supron texture dictionary")
    meshes=sorted(MODELS.glob("*.ydr"))
    if len(meshes)<15:raise ValueError("Incomplete imported Supron")
    planned=[]
    for mesh in meshes:
        slots=meta(mesh).get("material_slots",[])
        if len(slots)!=1:raise ValueError("Multiple/unmapped material slots "+mesh.name)
        xml,refs=material_xml(slots[0])
        compiled=build_ymat(xml)
        ymat=MATERIALS/(mesh.stem+".ymat")
        xmlpath=ymat.with_suffix(".ymat.xml")
        for target,data in ((ymat,compiled),(xmlpath,xml)):
            if target.is_file() and target.read_bytes()!=data:
                raise ValueError("Refusing to overwrite customized material "+str(target))
        planned.append((mesh,ymat,xmlpath,compiled,xml,refs,slots[0]["name"]))
    MATERIALS.mkdir(parents=True,exist_ok=True)
    records=[]
    for mesh,ymat,xmlpath,compiled,xml,refs,name in planned:
        if not ymat.exists():ymat.write_bytes(compiled)
        if not xmlpath.exists():xmlpath.write_bytes(xml)
        records.append({"mesh":mesh.name,"material":ymat.name,
           "sourceSlot":name,"textures":refs,"materialSHA256":sha(compiled)})
    result={"schema":"northstar.vehicle.supron-derived-pbr.v1",
            "originalREDengineShaderParity":False,
            "originalHandlingVerified":False,
            "textureDictionarySHA256":sha(YTD.read_bytes()),"components":records}
    path=ROOT/"out/qa/supron_material_reconstruction.json"
    path.parent.mkdir(parents=True,exist_ok=True)
    path.write_text(json.dumps(result,indent=2)+"\n","utf8")
    print(json.dumps({"materials":len(records),"uniqueRefs":sorted(set(r for item in records for r in item["textures"]))}))
if __name__=="__main__":run()
