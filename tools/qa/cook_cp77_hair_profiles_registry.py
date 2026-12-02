#!/usr/bin/env python3
"""Bake locally recovered RED4 Hair Profiles into NorthStar PBR hair swatches.
Preserves original gradient stops; RED4 anisotropic hair shader and strand dynamics
are not reproduced. Profile selections remain QA-only until runtime variant support.
"""
from pathlib import Path
import hashlib,json,xml.etree.ElementTree as ET
from tools.qa import cook_character_wardrobe as w
from tools.qa import build_cp77_distinct_hd_npcs as mat
from tools.qa import cook_cp77_male_hair as hair

RAW=w.ROOT.parent/"TMP/CP77WardrobeRegistry/raw"
STAGE=w.ROOT.parent/"TMP/CP77WardrobeRegistry/native/hair_profiles"
PREFIX="characters/wardrobe/materials/hair_profiles"
PACKER=w.ROOT.parent/"Tools/toolbelt/first_party/northstar/ytd_packer/bin/northstar-ytd-packer.exe"
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
    profiles=sorted(RAW.rglob("*.hp.json"))
    assert len(profiles)>=30,"Original hair profiles incomplete"
    n=512
    alpha=hair.gray("hh_long01_alpha01_r",n)
    gradient=hair.gray("hh_long01_grad01_r",n)
    strand=hair.gray("hh_long01_id01_r",n)
    root=ET.Element("YmatMaterialLibrary",version="2",schema="northstarcpp.ymat.material_library.v2")
    catalog=[]
    STAGE.mkdir(parents=True,exist_ok=True)
    for p in profiles:
        raw=p.with_suffix("")
        if not raw.is_file():raise FileNotFoundError(raw)
        data=json.loads(p.read_text("utf-8-sig"))["Data"]["RootChunk"]
        roots=hair.lut(data["gradientEntriesRootToTip"])
        ids=hair.lut(data["gradientEntriesID"])
        slug=p.name.removesuffix(".hp.json")
        table=[bytes(round(roots[g][k]*ids[s][k]/255) for k in range(3))
               for g in range(256) for s in range(256)]
        pixels=bytearray(n*n*4)
        for i,(opacity,g,s) in enumerate(zip(alpha,gradient,strand)):
            pixels[4*i:4*i+4]=table[g*256+s]+bytes((opacity,))
        png=STAGE/(slug+".png")
        hair.png(png,n,pixels)
        m=ET.SubElement(root,"Material",name=slug,shader="pbr.hair")
        ET.SubElement(m,"Surface",blend="masked",two_sided="true",alpha_cutoff=".2")
        tx=ET.SubElement(m,"Textures")
        ET.SubElement(tx,"Texture",slot="base_color",ref=PREFIX+"/profiles.ytd@"+slug)
        ET.SubElement(tx,"Texture",slot="hair_flow",ref="characters/wardrobe/materials/common_hair_flow/flow.ytd@long_flow")
        params=ET.SubElement(m,"Params")
        ET.SubElement(params,"Param",name="roughness",type="float",value=".42")
        ET.SubElement(params,"Param",name="metallic",type="float",value="0")
        preview=table[128*256+128].hex()
        catalog.append(dict(id=slug,source=raw.relative_to(RAW).as_posix(),sourceSha256=sha(raw),
                            imageSha256=sha(png),previewColor="#"+preview,
                            material=PREFIX+"/profiles.ymat@"+slug,sourceGradientStops=dict(
                                rootToTip=len(data["gradientEntriesRootToTip"]),strandId=len(data["gradientEntriesID"])),
                            runtimeSelectable=False,candidate=True,sourceGame="Cyberpunk 2077"))
        print("HAIR_PROFILE",slug,flush=True)
    ET.indent(root)
    xml=STAGE/"profiles.ymat.xml";ym=STAGE/"profiles.ymat";yt=STAGE/"profiles.ytd"
    xml.write_bytes(ET.tostring(root,encoding="utf8",xml_declaration=True))
    mat.run([mat.YMAT,"pack","--input",xml,"--output",ym,"--force"])
    mat.run([mat.YMAT,"verify","--input",ym])
    cmd=[PACKER,"pack"]
    for item in catalog:cmd+=["--texture",item["id"]+"="+str(STAGE/(item["id"]+".png"))]
    mat.run(cmd+["--output",yt],timeout=160)
    mat.run([PACKER,"validate","--input",yt],timeout=80)
    for p in (xml,ym,yt):mat.install(p,w.SH/PREFIX/p.name)
    manifest=dict(schema="northstar.wardrobe.hair_profiles.v1",profiles=catalog,
        originalSourceProfiles=len(profiles),originalGradientStopsPreserved=True,
        red4ShaderParity=False,originalStrandDynamicsPreserved=False)
    w.save(PREFIX+"/catalog.json",(json.dumps(manifest,indent=2)+"\n").encode())
    print("HAIR_PROFILE_BAKE_PASS",len(catalog))
if __name__=="__main__":main()
