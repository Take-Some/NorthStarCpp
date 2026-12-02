#!/usr/bin/env python3
"""Source-backed RED4 male appearance expansion. Local private import only.

Retain the original LOD1 geometry, UVs, normalized retargeted weights and
source-specific head normal. Hair palettes use original HP and cap gradients.
No RED4 skin/hair shader or facial animation parity is claimed.
"""
from pathlib import Path
import json,struct,hashlib,subprocess,xml.etree.ElementTree as ET
from tools.qa import cook_character_wardrobe as w
from tools.qa import build_female_urban_hd as hd
from tools.qa import build_cp77_distinct_hd_npcs as mat
from tools.qa import cook_cp77_male_hair as hair
from tools.qa.build_cp77_male_urban import SRC,exact,doc,male_extra_joint
BASE="characters/wardrobe/materials/male_diversity"
RIG="male_base_deformation_driven"
STAGE=SRC/"native_diversity"
HEAD=SRC/"head_variation"
HP=SRC/"hair_profile_variations"
YTD=w.ROOT.parent/"Tools/toolbelt/first_party/northstar/ytd_packer/bin/northstar-ytd-packer.exe"
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def mesh_part(mesh,ref):
    vbuf=bytearray();sbuf=bytearray();positions=[]
    for p,n,uv,joints,weights in mesh.vertices:
        p=hd.mesh_to_authored_coordinates(p);n=hd.mesh_to_authored_coordinates(n);positions.append(p)
        assert len(joints)==len(weights)==8 and abs(sum(weights)-1)<.008
        vbuf.extend(struct.pack("<8f",*(p+n+uv)))
        sbuf.extend(struct.pack("<4H4f4H4f",*joints[:4],*weights[:4],*joints[4:],*weights[4:]))
    bounds=tuple(min(p[i] for p in positions) for i in range(3))+tuple(max(p[i] for p in positions) for i in range(3))
    return (mesh.name,ref,len(positions),len(mesh.indices),list(struct.unpack("<6f",struct.pack("<6f",*bounds))),bytes(vbuf+sbuf+struct.pack("<"+str(len(mesh.indices))+"I",*mesh.indices)))
def main():
    STAGE.mkdir(parents=True,exist_ok=True)
    basis,rig,base=w.read("characters/wardrobe/Head/male_coverage_head.ydd")
    hd.RIG=w.SH/"characters/humanoid/skeletons"/(RIG+".ymt")
    _,native,world=hd.target_skeleton(187)
    root=ET.Element("YmatMaterialLibrary",version="2",schema="northstarcpp.ymat.material_library.v2")
    from tools.qa.cook_cp77_hair_flow import cook as cook_flow
    flow_ref=cook_flow()
    maps={}; pending=[]
    def material(name,mapped,masked=False):
        m=ET.SubElement(root,"Material",name=name,shader="pbr.skin" if name.startswith("head_") else "pbr.hair" if name.startswith("cards_") else "pbr.default")
        ET.SubElement(m,"Surface",blend="masked" if masked else "opaque",two_sided="true" if masked else "false",alpha_cutoff=".20" if masked else "0")
        tex=ET.SubElement(m,"Textures")
        for channel,key in mapped.items():ET.SubElement(tex,"Texture",slot=channel,ref=BASE+"/appearance.ytd@"+key)
        if name.startswith("cards_"):ET.SubElement(tex,"Texture",slot="hair_flow",ref=flow_ref)
        params=ET.SubElement(m,"Params")
        for k,t,v in [("base_color","color","1,1,1,1"),("metallic","float","0")]+([("roughness","float",".42")] if masked else [("roughness","float","1.0")] if "roughness" in mapped else []):
            ET.SubElement(params,"Param",name=k,type=t,value=v)
        return BASE+"/appearance.ymat@"+name
    # Material inheritance: young uses original pale profile d04, older
    # overrides Albedo with d03. Both use their own normal and inherited RM.
    maps["skin_pale"]=(exact(HEAD/"png","h0_001_ma_c__basehead_d04.png"),False)
    maps["skin_older"]=(exact(HEAD/"png","h0_001_ma_c__basehead_d03.png"),False)
    maps["skin_rm"]=(exact(HEAD/"png","h0_001_ma_c__basehead_rm01.png"),True)
    for slug,stem,alb in [("young","h0_002_ma_b__young","skin_pale"),("older","h0_022_ma_c__older","skin_older")]:
        f=SRC/"raw"/(stem+".glb");original=exact(SRC/"base",stem+".mesh")
        srcmeta=doc(exact(SRC/"base",stem+".mesh.json"))
        assert any(x["name"]["$value"]=="01_ca_pale" for x in srcmeta["materialEntries"])
        key="normal_"+slug;normal=STAGE/(key+".png")
        mat.source_normal(exact(HEAD/"png",stem+"_n01.png"),normal);maps[key]=(normal,True)
        ref=material("head_"+slug,{"base_color":alb,"normal":key,"roughness":"skin_rm"})
        parts=hd.read_source_glb(f,("head_"+slug,),native,world,extra_joint_mapper=male_extra_joint,bind_tolerance=.003)
        assert len(parts)==1
        face=mesh_part(parts[0],ref)
        # Preserve the exact source-backed neck piece from the existing body.
        neck=[p for p in base if p[0].startswith("neck")]
        assert len(neck)==1
        pending.append(("male_head_"+slug,"Head",[face]+neck,[str(original.relative_to(SRC))],dict(sourceMeshSha256=sha(original),sourceGlbSha256=sha(f),sourceLOD="LOD1",sourceMaterial="01_ca_pale",skinMaterialApproximation="original albedo, normal, roughness; no RED4 SSS or wrinkle blend",facialRigParity=False,sourceParts=[p.notes for p in parts])))
    # Original strand texture atlas for the already validated male cards.
    n=1024;alpha=hair.gray("hh_long01_alpha01_r",n);grad=hair.gray("hh_long01_grad01_r",n);strand=hair.gray("hh_long01_id01_r",n)
    for profile in ("black_carbon","brown_medium","ginger_copper"):
        hp=exact(HP,profile+".hp");j=doc(exact(HP,profile+".hp.json"))
        roots=hair.lut(j["gradientEntriesRootToTip"]);ids=hair.lut(j["gradientEntriesID"])
        colors=[[bytes(round(roots[g][k]*ids[s][k]/255) for k in range(3)) for s in range(256)] for g in range(256)]
        rgba=bytearray(n*n*4)
        for i,(a,g,s) in enumerate(zip(alpha,grad,strand)):rgba[i*4:i*4+4]=colors[g][s]+bytes([a])
        cardkey="cards_"+profile;card=STAGE/(cardkey+".png");hair.png(card,n,rgba);maps[cardkey]=(card,False)
        capsrc=exact(HP/"png","hh_cap_grad__"+profile+".png")
        ramp=subprocess.check_output([str(mat.MAGICK),str(capsrc),"-resize","256x1!","-alpha","off","-depth","8","rgb:-"]);assert len(ramp)==768
        cardmat=material(cardkey,{"base_color":cardkey},True)
        for style,stem,mask in [("pompadour","hh_025_ma__pompadour","masktga"),("scavenger","hh_027_ma__scavenger","mask")]:
            d=hair.gray(stem+"_cap_d02",n);a=hair.gray(stem+"_cap_"+mask,n);pixels=bytearray(n*n*4)
            for i,(v,opacity) in enumerate(zip(d,a)):pixels[i*4:i*4+4]=ramp[v*3:v*3+3]+bytes([opacity])
            capkey=style+"_"+profile+"_cap";cap=STAGE/(capkey+".png");hair.png(cap,n,pixels);maps[capkey]=(cap,False)
            capmat=material(capkey,{"base_color":capkey},True)
            source="characters/wardrobe/Hair/male_"+style+".ydd";b,r,parts=w.read(source)
            assert b==basis and w.rig_signature(r)==w.rig_signature(rig) and len(parts)==2
            selected=[(p[0],cardmat if "cards" in p[0] else capmat,*p[2:]) for p in parts]
            pending.append(("male_"+style+"_"+profile,"Hair",selected,[source],dict(hairFit="unknown",hairProfile=profile,sourceProfileSha256=sha(hp),sourceCapGradientSha256=sha(exact(HP,"hh_cap_grad__"+profile+".xbm")),materialApproximation="original HP and cap gradient baked masked PBR",geometryUnchanged=True)))
    ET.indent(root);xml=STAGE/"appearance.ymat.xml";xml.write_bytes(ET.tostring(root,encoding="utf8",xml_declaration=True))
    ym=STAGE/"appearance.ymat";yt=STAGE/"appearance.ytd"
    mat.run([mat.YMAT,"pack","--input",xml,"--output",ym,"--force"]);mat.run([mat.YMAT,"verify","--input",ym])
    cmd=[YTD,"pack"]
    for k,(p,linear) in maps.items():cmd+=["--texture",k+"="+str(p)]
    for k,(p,linear) in maps.items():
        if linear:cmd+=["--linear-entry",k]
    mat.run(cmd+["--output",yt],timeout=120);mat.run([YTD,"validate","--input",yt])
    for f in (xml,ym,yt):mat.install(f,w.SH/BASE/f.name)
    items=[]
    for id,cat,parts,source,meta in pending:
        item=w.emit(id,cat,parts,basis,rig,source,rig_id=RIG,candidate=True,**meta)
        items.append(item)
    result=dict(schema="northstar.wardrobe.male_diversity.v1",items=items,sourceGame="Cyberpunk 2077",red4ShaderParity=False,visualCombinationApproval=False)
    w.save(BASE+"/import.json",(json.dumps(result,indent=2)+"\n").encode())
    print("DIVERSITY_COOK_PASS",[(x["id"],x["vertices"],x["triangles"]) for x in items])
if __name__=="__main__":main()
