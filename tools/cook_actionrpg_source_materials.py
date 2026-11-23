#!/usr/bin/env python3
"""Cook Unreal Material/MI source metadata to NorthStar NEF8 YMAT v2.

All 105 material identities stay distinct, with source parameter provenance.
Supports base color / normal / masked/two-sided and roughness approximations.
The master UE shader graph, UV animation and multi-layer blends remain pending.
"""
from __future__ import annotations
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:sys.path.insert(0,str(ROOT))
PROJECT=ROOT.parent/"Projects"/"ActionRPG_NorthStar"
MIGRATION=PROJECT/"migration"
from tools.pack_native_ymat import build_ymat
from tools.asset_pipeline import material_names

def save_once(file:Path,content:bytes):
    file.parent.mkdir(parents=True,exist_ok=True)
    if file.exists() and file.read_bytes()!=content:
        # Rebuild only when explicitly requested, always retaining a
        # reversible original generated output. No source UE package edits.
        if os.getenv("NORTHSTAR_REPAIR_SOURCE_YMAT")!="1":
            raise FileExistsError("Refuse to replace existing authored material: "+str(file))
        base=PROJECT.resolve()
        if not file.resolve().is_relative_to(base):
            raise ValueError("Refuse to repair outside ActionRPG project")
        backup=MIGRATION/"backups_before_graph_role_repair"/file.resolve().relative_to(base)
        backup.parent.mkdir(parents=True,exist_ok=True)
        old=file.read_bytes()
        if backup.exists() and backup.read_bytes()!=old:
            # Never clobber previously preserved material generations.
            backup=backup.with_name(
                backup.stem+"__"+hashlib.sha256(old).hexdigest()[:16]+backup.suffix)
        if backup.exists() and backup.read_bytes()!=old:
            raise ValueError("Versioned source YMAT backup mismatch: "+str(file))
        if not backup.exists():backup.write_bytes(old)
        temp=file.with_suffix(file.suffix+".generated_temp")
        temp.write_bytes(content)
        temp.replace(file)
    if not file.exists():
        with file.open("xb") as writer:writer.write(content)

def cook():
    source=json.loads((MIGRATION/"material_source_bindings.json").read_text("utf-8"))
    media=json.loads((MIGRATION/"embedded_media_report.json").read_text("utf-8"))
    materials={row["package"]:row for row in source["materials"]}
    native_textures={}
    for row in media["files"].values():
        if row["status"]!="cooked_ytd":continue
        name=row["native_path"].removeprefix("textures/unreal/").removesuffix(".ytd")
        native_textures["/Game/"+name]=row["native_path"]+"@"+Path(name).name
    products=[]
    errors=[]
    for item in source["materials"]:
        package=item["package"]
        stem=package.split("/")[-1]
        # A MaterialInstance can inherit from another MaterialInstance.
        # Walk to the actual master Material for shader domain/blend mode
        # and default texture expression discovery. Keep the most-derived
        # instance overrides in item, never replace them with the parent.
        parent=item
        visited=set()
        while parent.get("class")=="MaterialInstanceConstant":
            parent_name=parent.get("parent","").split(".",1)[0]
            if not parent_name or parent_name in visited:
                raise ValueError("Invalid Unreal MaterialInstance parent chain: "+package)
            visited.add(parent_name)
            if parent_name not in materials:
                break
            parent=materials[parent_name]
        settings=parent.get("surface_settings",{})
        masking="BLEND_MASKED" in settings.get("blend_mode","")
        source_blend=settings.get("blend_mode","")
        transparent="BLEND_TRANSLUCENT" in source_blend
        additive="BLEND_ADDITIVE" in source_blend
        modulate="BLEND_MODULATE" in source_blend
        two_sided=settings.get("two_sided","False")=="True"
        unlit="MSM_UNLIT" in settings.get("shading_model","")
        blend=("masked" if masking else
               "additive" if additive else
               "modulate" if modulate else
               "translucent" if transparent else "opaque")
        try:
            clip=max(0.,min(1.,float(settings.get("opacity_mask_clip_value",0.3333))))
        except (ValueError,TypeError):clip=.3333
        params={}
        raw_tex=[]
        if item["class"]=="MaterialInstanceConstant":
            for entry in item.get("inherited_texture_parameters",[]):
                raw_tex.append((entry["name"],entry["texture"],"inherited"))
            for entry in item.get("textures",[]):
                raw_tex.append((entry["name"],entry["value"],"override"))
            raw_scalars={x["name"].casefold():float(x["value"])
                         for x in item.get("scalars",[])}
        else:
            raw_scalars={}
        samples=parent.get("expressions",[])
        for expression in samples:
            texture=expression.get("texture","")
            if not texture:continue
            key=expression.get("parameter_name","")
            kind=expression.get("sampler_type","")
            if not key:
                # Unreal's unnamed TextureSample nodes are not equivalent
                # parameters. Never let a dissolve/emissive/mask map silently
                # override a genuine diffuse sample as "Diffuse".
                stem_ref=texture.rsplit("/",1)[-1].split(".",1)[0].casefold()
                if "SAMPLERTYPE_NORMAL" in kind or stem_ref.endswith("_n"):
                    key="NRM"
                elif stem_ref.endswith(("_m","_mask","_metal","_ao")):
                    key="Mask"
                elif stem_ref.endswith(("_e","_emissive")):
                    key="Emissive"
                elif stem_ref.endswith(("_r","_roughness")):
                    key="RoughnessTex"
                elif "SAMPLERTYPE_COLOR" in kind:
                    key="Diffuse"
                else:
                    key="Other"
            raw_tex.append((key,texture,"graph"))
        # Named parameter override takes precedence over corresponding default.
        resolved={}
        for key,texture,origin in raw_tex:
            rank={"graph":0,"inherited":1,"override":2}[origin]
            slot=key.casefold()
            if slot not in resolved or rank>resolved[slot][0]:
                resolved[slot]=(rank,texture,origin,key)
        base=normal=mask=None
        used=[]
        missing=[]
        for _,uri,origin,key in resolved.values():
            package_ref=uri.split(".",1)[0]
            native=native_textures.get(package_ref)
            if not native:
                missing.append({"parameter":key,"source_texture":package_ref})
                continue
            role=key.casefold()
            if any(t in role for t in ("nrm","normal","bump")):
                normal=normal or native; recognized="normal"
            elif any(t in role for t in ("diff","albedo","base","color","colormap")):
                base=base or native; recognized="base_color"
            elif any(t in role for t in ("mask","opacity","alpha")):
                mask=mask or native; recognized="mask"
            else:
                recognized="unresolved_parameter"
            used.append({"parameter":key,"role":recognized,"texture":native,
                         "source":"unreal_"+origin})
        approximation=""
        if base is None and mask is not None:
            # A procedural master rock material uses mask and normal texture,
            # with no explicit albedo input. The mask is the only source of
            # surface variation; use as a visible grayscale proxy, not claimed
            # equivalent to the UE material graph.
            base=mask
            approximation="MASK_AS_ALBEDO_GRAYSCALE_PREVIEW"
        roughness=raw_scalars.get("roughness")
        if roughness is None:
            values=[v for k,v in raw_scalars.items() if "roughness" in k]
            roughness=sum(values)/len(values) if values else .72
        metallic=raw_scalars.get("metallic",.0)
        roughness=max(.0,min(1.,roughness))
        metallic=max(.0,min(1.,metallic))
        root=ET.Element("YmatMaterialLibrary",version="2",
                        schema="northstarcpp.ymat.material_library.v2")
        material=ET.SubElement(root,"Material",name=stem,shader="unlit" if unlit else "pbr.default")
        ET.SubElement(material,"Surface",blend=blend,two_sided=str(two_sided).lower(),
                      alpha_cutoff=str(clip if masking else 0))
        textures=ET.SubElement(material,"Textures")
        if base:ET.SubElement(textures,"Texture",slot="base_color",ref=base)
        if normal:ET.SubElement(textures,"Texture",slot="normal",ref=normal)
        attributes=ET.SubElement(material,"Params")
        for key,kind,value in (
            ("base_color","color","1,1,1,1"),
            ("roughness","float",format(roughness,".8g")),
            ("metallic","float",format(metallic,".8g"))):
            ET.SubElement(attributes,"Param",name=key,type=kind,value=value)
        ext=ET.SubElement(material,"Extensions")
        ET.SubElement(ext,"Property",name="shading_model").text=(
            "unlit" if unlit else "pbr")
        ET.SubElement(ext,"Property",name="surface_domain").text="surface"
        ET.SubElement(ext,"Property",name="source_unreal_package").text=package
        ET.SubElement(ext,"Property",name="source_unreal_parent").text=item.get("parent","")
        if additive or modulate:
            ET.SubElement(ext,"Property",name="source_unreal_blend_mode").text=source_blend
            ET.SubElement(ext,"Property",name="source_unreal_shading_model").text=settings.get("shading_model","")
        ET.SubElement(ext,"Property",name="source_unreal_fidelity").text=(
            approximation or "approximate_primary_texture_bindings")
        ET.indent(root,space="  ")
        xml=b'<?xml version="1.0" encoding="utf-8"?>\n'+ET.tostring(
            root,encoding="utf-8")+b"\n"
        relative=package.removeprefix("/Game/")
        xml_path=MIGRATION/"material_source_xml"/(relative+".ymat.xml")
        target=PROJECT/"assets"/"materials"/"unreal_sources"/(relative+".ymat")
        try:
            data=build_ymat(xml)
            save_once(xml_path,xml)
            save_once(target,data)
            if material_names(target)!=[stem]:
                raise RuntimeError("Cooked material identity mismatch")
            products.append({
                "unreal_material":package,
                "class":item["class"],
                "source_parent":item.get("parent",""),
                "native_reference":target.relative_to(PROJECT/"assets").as_posix()+"@"+stem,
                "native_sha256":hashlib.sha256(data).hexdigest(),
                "source_xml":xml_path.relative_to(PROJECT).as_posix(),
                "texture_slots":used,
                "missing_source_textures":missing,
                "base_color":base,
                "normal":normal,
                "source_mask":mask,
                "blend":blend,
                "shading_model":"unlit" if unlit else "pbr",
                "approximation":approximation,
                "fidelity":"partial UE material parameter conversion; no graph node equivalence"
            })
        except Exception as exc:
            errors.append({"material":package,"error":str(exc)[:650]})
    report={
        "schema":"northstar.actionrpg.material_port.v1",
        "source_count":len(source["materials"]),
        "cooked_count":len(products),
        "error_count":len(errors),
        "errors":errors,
        "materials":products
    }
    output=MIGRATION/"native_source_materials.json"
    output.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",
                      encoding="utf-8")
    return {
        "source_materials":len(source["materials"]),
        "cooked_materials":len(products),
        "with_base_color":sum(bool(p["base_color"]) for p in products),
        "with_normal":sum(bool(p["normal"]) for p in products),
        "masked":sum(p["blend"]=="masked" for p in products),
        "mask_as_color_proxies":sum(bool(p["approximation"]) for p in products),
        "unresolved_texture_slots":sum(len(p["missing_source_textures"]) for p in products),
        "errors":errors[:10],
        "report":str(output)
    }

if __name__=="__main__":
    print(json.dumps(cook(),ensure_ascii=False,indent=2))
