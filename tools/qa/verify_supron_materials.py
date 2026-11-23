"""Verify source-backed Supron YMAT and native NETD texture identities."""
from pathlib import Path
import json,struct,sys,zlib,xml.etree.ElementTree as ET
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.restore_supron_materials import ASSETS,MODELS,MATERIALS,YTD,meta
from tools.pack_native_ymat import build_ymat
def names():
    d=YTD.read_bytes()
    if d[:4]!=b"NEF8":raise ValueError("Invalid Supron dictionary")
    raw=zlib.decompress(d[-struct.unpack_from("<Q",d,16)[0]:],-15)
    if raw[:4]!=b"NETD":raise ValueError("Invalid NETD")
    idx=struct.unpack_from("<Q",raw,16)[0]
    if raw[idx:idx+4]!=b"NTDX":raise ValueError("Invalid dictionary index")
    _,stride,_,count,_,off,_,namesoff=struct.unpack_from("<HHIIIIII",raw,idx+4)
    if stride!=64 or not 0<count<=256:raise ValueError("Invalid dictionary directory")
    found=set()
    for i in range(count):
        pos,size=struct.unpack_from("<IH",raw,idx+off+i*stride+24)
        begin=idx+namesoff+pos
        if size<=0 or begin+size>len(raw):raise ValueError("Texture name out of bounds")
        name=raw[begin:begin+size].decode("utf8")
        if name in found:raise ValueError("Duplicate texture dictionary name")
        found.add(name)
    return found
def run():
    existing=names()
    assert {"supron_d","supron_m","supron_n","supron_r"}<=existing
    rows=[]
    for model in sorted(MODELS.glob("*.ydr")):
        source=meta(model)["material_slots"]
        if len(source)!=1:raise ValueError("Unexpected source slots")
        xmlpath=MATERIALS/(model.stem+".ymat.xml")
        raw=xmlpath.read_bytes()
        root=ET.fromstring(raw)
        mats=root.findall("Material")
        if len(mats)!=1 or mats[0].attrib["name"]!=source[0]["name"]:
            raise ValueError("Source material slot mismatch "+model.name)
        blend=mats[0].find("Surface").attrib["blend"]
        wanted="translucent" if source[0]["blend_mode"]=="alpha" else source[0]["blend_mode"]
        if blend!=wanted:raise ValueError("Source opacity mode mismatch "+model.name)
        cutoff=float(mats[0].find("Surface").attrib["alpha_cutoff"])
        if blend!="masked" and cutoff!=0:
            raise ValueError("Invalid cutout for opaque/glass Supron: "+model.name)
        if blend=="translucent":
            params={x.attrib["name"]:x.attrib["value"] for x in mats[0].find("Params").findall("Param")}
            source_opacity=float(source[0].get("shading",{}).get("opacity",1))
            if abs(float(params["base_color"].split(",")[-1])-source_opacity)>1e-6:
                raise ValueError("Glass opacity mismatch: "+model.name)
        refs=[t.attrib["ref"] for t in mats[0].find("Textures").findall("Texture")]
        source_refs=[t["asset_ref"] for t in source[0].get("textures",[])]
        if refs!=source_refs or any(ref.rsplit("@",1)[-1] not in existing for ref in refs):
            raise ValueError("Unresolved source texture "+model.name)
        if build_ymat(raw)!=(MATERIALS/(model.stem+".ymat")).read_bytes():
            raise ValueError("Packed YMAT differs from source XML")
        rows.append({"name":model.stem,"blend":blend,"textureCount":len(refs)})
    return {"schema":"northstar.supron.material-reference-qa.v1",
      "status":"PASS","textureNames":sorted(existing),"components":rows,
      "originalREDengineShaderParity":False}
if __name__=="__main__":
    r=run()
    output=ROOT/"out/qa/supron_material_verify.json"
    output.parent.mkdir(parents=True,exist_ok=True)
    output.write_text(json.dumps(r,indent=2)+"\n","utf8")
    print(json.dumps({"status":r["status"],"components":len(r["components"]),
     "transparent":sum(x["blend"]=="translucent" for x in r["components"]),
     "textureNames":r["textureNames"]}))
