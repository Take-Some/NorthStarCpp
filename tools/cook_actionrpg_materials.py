#!/usr/bin/env python3
"""Derive *approximate* NorthStar PBR YMATs from recovered original textures.

This maps original diffuse and normal assets into native YMAT references.
It does NOT recreate UE Material graphs, material instances, scalar parameters,
Niagara renderers or the exact lighting response. Preserve provenance.
"""
from __future__ import annotations
import hashlib
import json
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0,str(ROOT))
PROJECT=ROOT.parent/"Projects"/"ActionRPG_NorthStar"
SOURCE_REPORT=PROJECT/"migration"/"embedded_media_report.json"
MANIFEST=PROJECT/"migration"/"derived_materials_report.json"
from tools.pack_native_ymat import build_ymat
from tools.asset_pipeline import material_names


def write_idempotent(path: Path, content: bytes):
    path.parent.mkdir(parents=True,exist_ok=True)
    if path.exists():
        if path.read_bytes()!=content:
            raise FileExistsError("Refusing to overwrite authored material: "+str(path))
        return
    with path.open("xb") as out:out.write(content)


def cook() -> dict:
    media=json.loads(SOURCE_REPORT.read_text("utf-8"))
    textures={}
    for row in media["files"].values():
        if row.get("status")!="cooked_ytd":continue
        resource=Path(row["native_path"])
        key=(resource.parent.as_posix(),resource.stem)
        if key in textures:
            raise ValueError("Duplicate texture: "+str(resource))
        textures[key]=row
    derived=[]
    ignored=[]
    for (directory,name),source in sorted(textures.items()):
        match=re.fullmatch(r"(T_.+)_(D|Diffuse|BaseColor|BC|Albedo)",name,re.I)
        if not match:continue
        group=match.group(1)
        alias="M_"+group.removeprefix("T_")
        normal=next((textures[(directory,group+suffix)]
                     for suffix in ("_N","_Normal") if
                     (directory,group+suffix) in textures),None)
        root=ET.Element("YmatMaterialLibrary",version="2",
                        schema="northstarcpp.ymat.material_library.v2")
        mat=ET.SubElement(root,"Material",name=alias,shader="pbr.default")
        ET.SubElement(mat,"Surface",blend="opaque",two_sided="false",alpha_cutoff="0")
        slots=ET.SubElement(mat,"Textures")
        diffuse_ref=source["native_path"]+"@"+name
        ET.SubElement(slots,"Texture",slot="base_color",ref=diffuse_ref)
        normal_ref=""
        if normal is not None:
            normal_name=Path(normal["native_path"]).stem
            normal_ref=normal["native_path"]+"@"+normal_name
            ET.SubElement(slots,"Texture",slot="normal",ref=normal_ref)
        params=ET.SubElement(mat,"Params")
        for key,kind,value in (
            ("base_color","color","1,1,1,1"),
            ("roughness","float","0.72"),
            ("metallic","float","0")):
            ET.SubElement(params,"Param",name=key,type=kind,value=value)
        ext=ET.SubElement(mat,"Extensions")
        ET.SubElement(ext,"Property",name="shading_model").text="pbr"
        ET.SubElement(ext,"Property",name="surface_domain").text="surface"
        ET.indent(root,space="  ")
        xml=b'<?xml version="1.0" encoding="utf-8"?>\n'+ET.tostring(
            root,encoding="utf-8")+b"\n"
        # A separate source XML authoring file. Only .ymat goes into runtime assets.
        relative=Path(directory).relative_to("textures/unreal")
        xml_path=PROJECT/"migration"/"derived_material_sources"/relative/(alias+".ymat.xml")
        ymat_path=PROJECT/"assets"/"materials"/"unreal"/relative/(alias+".ymat")
        native=build_ymat(xml)
        write_idempotent(xml_path,xml)
        write_idempotent(ymat_path,native)
        if material_names(ymat_path)!=[alias]:
            raise ValueError("Invalid cooked YMAT member identity")
        derived.append({
            "name":alias,
            "native_path":ymat_path.relative_to(PROJECT/"assets").as_posix()+"@"+alias,
            "source_xml":xml_path.relative_to(PROJECT).as_posix(),
            "diffuse":diffuse_ref,"normal":normal_ref,
            "native_sha256":hashlib.sha256(native).hexdigest(),
            "fidelity":"heuristic_base_color_and_normal_only"
        })
    result={
        "schema":"northstar.actionrpg.material_cook.v1",
        "source_textures":len(textures),
        "derived_materials":len(derived),
        "fidelity":"approximate PBR bindings only; original UE shader graphs not decoded",
        "materials":derived
    }
    MANIFEST.write_text(json.dumps(result,ensure_ascii=False,indent=2)+"\n",
                        encoding="utf-8")
    return {"materials":len(derived),"native_textures":len(textures),
            "normal_mapped":sum(bool(x["normal"]) for x in derived),
            "report":str(MANIFEST)}


if __name__=="__main__":
    print(json.dumps(cook(),ensure_ascii=False,indent=2))
