#!/usr/bin/env python3
"""Private NorthStarCpp port of Cyberpunk's built-in El Coyote Cojo benchmark area.

Original sector placements and light parameters are read from installed game
assets. Meshes MUST be extracted/exported separately (no placeholder geometry).
REDengine-specific material, shadow, atmosphere and GI semantics are NOT assumed
to be identical to NorthStar. No third-party game assets should enter Git.
"""
from __future__ import annotations
import argparse
from collections import Counter
import hashlib
import json
import math
from pathlib import Path
import struct
import sys
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.dev.scene_binary import _text,pack_listfile,read_nef8_scene_records,validate_nef8_scene
from tools.dev.cp77_glb_to_ydr import to_native
from tools.pack_native_ymat import build_ymat
import tools.import_cp77_original_street as cp

PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
SECTORS=PROJECT/"benchmark_elcoyote_sectors"
GLB=PROJECT/"benchmark_elcoyote_export"
MODELS=PROJECT/"assets/models/cp77_benchmark"
MATERIALS=PROJECT/"assets/materials"
ORIGIN=(-1260.,-989.,12.)
MAX_LIGHTS=224  # Leave room for project sunlight / skylight.
MAX_GEOMETRY=1250
MAX_MESHES=144

def source_rows():
    cp.SOURCE=SECTORS
    cp.ORIGIN=ORIGIN
    cp.MAX_RANGE=185
    return cp.instances()

def chosen_assets(rows):
    counts=Counter(x["mesh"] for x in rows)
    categories=[
        ("architecture",74,lambda s:"\\architecture\\" in s),
        ("streets",24,lambda s:"\\street\\" in s),
        ("furniture",20,lambda s:any(t in s for t in ("\\furniture\\","\\dining_accessories\\","\\barrel\\"))),
        ("lighting",14,lambda s:"\\lighting\\" in s or "light" in Path(s).stem.lower()),
        ("signage",12,lambda s:"\\advertising\\" in s),
        ("utility",20,lambda s:any(t in s for t in ("\\public_utility\\","\\electronics\\"))),
        ("extra",18,lambda s:True)
    ]
    selected=[]
    for category,limit,predicate in categories:
        ranked=sorted((s for s in counts if predicate(s.lower()) and s not in selected),
                      key=lambda s:(-counts[s],s))
        selected.extend(ranked[:limit])
    # Preserve native basename uniqueness: avoid accidental model substitution.
    stems=Counter(Path(x).stem.lower() for x in selected)
    selected=[x for x in selected if stems[Path(x).stem.lower()]==1]
    for ref in sorted(counts):
        if 'el_coyote_cojo_bar_signage' in ref.lower() and ref not in selected:
            selected.insert(0,ref)
    return selected[:MAX_MESHES],counts

def materials():
    MATERIALS.mkdir(parents=True,exist_ok=True)
    colors={
        "concrete":("0.52,0.52,0.51,1","0.92","0"),
        "architecture":("0.45,0.42,0.40,1","0.75","0.12"),
        "metal":("0.52,0.53,0.55,1","0.47","0.66"),
        "signage":("0.59,0.27,0.27,1","0.43","0.11"),
        "props":("0.49,0.46,0.42,1","0.69","0.07"),
    }
    doc=ET.Element("YmatMaterialLibrary",version="2",
                   schema="northstarcpp.ymat.material_library.v2")
    for name,(rgba,rough,metal) in colors.items():
        m=ET.SubElement(doc,"Material",name=name,shader="pbr.default")
        ET.SubElement(m,"Surface",blend="opaque",two_sided="false",alpha_cutoff="0")
        ET.SubElement(m,"Textures")
        params=ET.SubElement(m,"Params")
        for pname,ptype,value in (
            ("base_color","color",rgba),("roughness","float",rough),
            ("metallic","float",metal)):
            ET.SubElement(params,"Param",name=pname,type=ptype,value=value)
    ET.indent(doc,space="  ")
    xml=b'<?xml version="1.0" encoding="utf-8"?>\n'+ET.tostring(doc,encoding="utf-8")+b"\n"
    (MATERIALS/"cp77_benchmark.ymat.xml").write_bytes(xml)
    (MATERIALS/"cp77_benchmark.ymat").write_bytes(build_ymat(xml))
    return colors

def mat_group(path):
    s=path.lower()
    if "\\street\\" in s or "sidewalk" in s:return "concrete"
    if "\\advertising\\" in s:return "signage"
    if "\\lighting\\" in s or "vent" in s or "fuse_box" in s:return "metal"
    if "\\architecture\\" in s:return "architecture"
    return "props"

def as_pos(p):
    x,y,z=(float(p[k]) for k in "XYZ")
    return (x-ORIGIN[0],z-ORIGIN[2],-(y-ORIGIN[1]))

def source_lights():
    lights=[]
    for sector in sorted(SECTORS.rglob("*.streamingsector.json")):
        data=json.loads(sector.read_text())["Data"]["RootChunk"]
        nodes=data["nodes"]
        for item in data["nodeData"]["Data"]:
            index=int(item["nodeIdx"])
            if index>=len(nodes):continue
            node=nodes[index]["Data"]
            if node.get("$type")!="worldStaticLightNode" or node.get("isVisibleInGame",1)==0:
                continue
            trans=item.get("transform",{})
            position=trans.get("position")
            if not isinstance(position,dict):continue
            xyz=tuple(float(position[k]) for k in "XYZ")
            if abs(xyz[0]-ORIGIN[0])>180 or abs(xyz[1]-ORIGIN[1])>90:
                continue
            source={
                "sector":sector.name,
                "node_index":index,
                "source_xyz":xyz,
                "source_type":node.get("type"),
                "source_unit":node.get("unit"),
                "source_intensity":float(node.get("intensity",0)),
                "source_radius":float(node.get("radius",0)),
                "source_outer_angle":float(node.get("outerAngle",0)),
                "source_color_rgb":{c:int(node.get("color",{}).get(c,255)) for c in ("Red","Green","Blue")},
                "source_ies":node.get("iesProfile",{}).get("DepotPath",{}).get("$value"),
                "source_area_shape":node.get("areaShape",""),
                "source_shadows":node.get("enableLocalShadows",0),
                "source_orientation":trans.get("orientation",{}),
            }
            lights.append(source)
    # The same prefab may be projected into more than one sector/LOD.
    seen=set();result=[]
    for l in sorted(lights,key=lambda l:(math.dist(l["source_xyz"],ORIGIN),l["sector"],l["node_index"])):
        k=(tuple(round(v,2) for v in l["source_xyz"]),l["source_type"],
           tuple(l["source_color_rgb"].values()))
        if k in seen:continue
        seen.add(k);result.append(l)
    return result

def spot_direction(q):
    # RED4 local forward (0,0,-1) rotated by source quaternion then Z-up -> Y-up.
    x=float(q.get("i",0));y=float(q.get("j",0));z=float(q.get("k",0));w=float(q.get("r",1))
    # Rotation vector for v=(0,0,-1).
    dx=-2*(x*z+w*y)
    dy=-2*(y*z-w*x)
    dz=-(1-2*(x*x+y*y))
    # World basis: (redX,redZ,-redY)
    d=(dx,dz,-dy)
    norm=math.sqrt(sum(v*v for v in d))
    return tuple(v/norm for v in d) if norm>1e-6 else (0,-1,0)

def light_blob(source):
    typ=str(source["source_type"])
    kind="spot" if typ in ("LT_Spot","LT_AreaSpot") else "point"
    # NorthStar currently uses non-photometric shader units; converting
    # RED lumens to a bounded preview intensity is intentionally approximate.
    lumens=source["source_intensity"]
    intensity=min(25.,max(.05,lumens/20.)) if math.isfinite(lumens) else 1.
    radius=min(80.,max(1.,source["source_radius"]*3))
    rgb=tuple(pow(source["source_color_rgb"][s]/255,2.2) for s in ("Red","Green","Blue"))
    direction=spot_direction(source["source_orientation"])
    cone=math.cos(math.radians(max(1.,min(89.,source["source_outer_angle"])))) if kind=="spot" else -1.
    vals=(*as_pos(dict(zip("XYZ",source["source_xyz"]))),radius,
          *rgb,intensity,*direction,cone)
    if not all(math.isfinite(v) for v in vals):return None
    payload=(kind+" "+" ".join(format(v,".8g") for v in vals)).encode("ascii")
    return (7,0,_text("engine.render.light")+struct.pack("<II",2,len(payload))+payload)

def build():
    if not SECTORS.is_dir():raise RuntimeError("Missing original El Coyote sector extracts")
    rows=source_rows()
    chosen,_=chosen_assets(rows)
    if not chosen:raise RuntimeError("No source meshes selected")
    materials()
    MODELS.mkdir(parents=True,exist_ok=True)
    imported={};failures={}
    for ref in chosen:
        stem=Path(ref).stem
        source=GLB/Path(ref).with_suffix(".glb")
        if not source.is_file():
            failures[ref]="Missing exported source GLB"
            continue
        try:
            name=stem+".ydr"
            material="materials/cp77_benchmark.ymat@"+mat_group(ref)
            res=to_native(source,MODELS/name,material)
            imported[ref]={**res,"asset_path":"models/cp77_benchmark/"+name}
        except (ValueError,RuntimeError,OverflowError) as error:
            failures[ref]=str(error)
    if not imported:
        raise RuntimeError("No authentic game meshes converted; extract source assets first")
    fixtures,last_id=cp.player_components()
    records=[(1,0,_text("Cyberpunk 2077 - El Coyote Cojo Built-in Benchmark")+
              struct.pack("<fffII",160,320,1,64,64)),*fixtures]
    placed=[]
    cap=Counter()
    uid=last_id+1
    # Include structural nodes before furniture/props; avoid 1k identical scraps.
    category_order={"architecture":0,"concrete":1,"signage":2,"metal":3,"props":4}
    for row in sorted(rows,key=lambda r:(category_order[mat_group(r["mesh"])],
                                         r["source_sector"],r["instance_slot"])):
        if row["mesh"] not in imported:continue
        # Keep geometrical scene scale faithful, but bound per-mesh instances.
        if cap[row["mesh"]]>=30 or len(placed)>=MAX_GEOMETRY:continue
        ref=imported[row["mesh"]]["asset_path"]
        name="CP77 benchmark "+Path(row["mesh"]).stem[:35]+" "+str(uid)
        records.append(cp.entity_at(name,uid,row,ref))
        placed.append({**row,"entity_id":uid,"native_asset":ref})
        cap[row["mesh"]]+=1
        uid+=1
    original_lights=source_lights()
    sources=[]
    for source in original_lights[:MAX_LIGHTS]:
        blob=light_blob(source)
        if blob is not None:
            records.append(blob);sources.append(source)
    out=PROJECT/"benchmark_elcoyote.nscn"
    data=pack_listfile(records,record_versions={2:2})
    if validate_nef8_scene(data)!=len(records):raise RuntimeError("Corrupt NEF8 Scene V3")
    out.write_bytes(data)
    m={
        "schema":"northstar.cp77.original-benchmark.v1",
        "source_game":r"C:\Games\Cyberpunk 2077",
        "source_scene":"base\\streaming\\test\\benchmark\\benchmark_scene.scene",
        "source_world":"base\\worlds\\03_night_city\\03_night_city.world",
        "reference_bar":"El Coyote Cojo, Heywood",
        "world_origin_red4_xyz":ORIGIN,
        "original_sector_count":len(list(SECTORS.rglob("*.streamingsector.json"))),
        "mesh_resources_imported":len(imported),
        "mesh_placements":len(placed),
        "original_light_nodes_preserved":len(sources),
        "source_light_nodes_discovered":len(original_lights),
        "northstar_light_unit":"approximate RED lumen -> shader nonphotometric scale",
        "original_textures_imported":False,
        "original_gi_imported":False,
        "original_decals_imported":False,
        "camera_marker_exact_world_pose_confirmed":False,
        "camera_animation_simd_decoded":False,
        "notes":["Actual CR2W geometry, source transforms and light color/position/angle recovered.",
                 "Materials currently authored approximations; original RED multilayer masks and textures pending.",
                 "Scene is a partial original map, not full engine parity."],
        "source_meshes":imported,"failed_meshes":failures,
        "placements":placed,"lights":sources
    }
    (PROJECT/"benchmark_elcoyote_manifest.json").write_text(
        json.dumps(m,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    return {k:m[k] for k in ("original_sector_count","mesh_resources_imported",
                              "mesh_placements","source_light_nodes_discovered",
                              "original_light_nodes_preserved")}

def verify():
    m=json.loads((PROJECT/"benchmark_elcoyote_manifest.json").read_text(encoding="utf-8"))
    r=read_nef8_scene_records((PROJECT/"benchmark_elcoyote.nscn").read_bytes())
    assert len([x for x in r if x[0]==2])>=m["mesh_placements"]
    assert len([x for x in r if x[0]==7])>=m["original_light_nodes_preserved"]
    for ref,info in m["source_meshes"].items():
        file=PROJECT/"assets"/info["asset_path"]
        if hashlib.sha256(file.read_bytes()).hexdigest()!=info["sha256"]:
            raise ValueError("Native mesh SHA mismatch: "+str(file))
    return {"scene_valid":True,"records":len(r),"meshes_verified":len(m["source_meshes"])}

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--selection",action="store_true")
    parser.add_argument("--verify",action="store_true")
    a=parser.parse_args()
    if a.selection:
        paths,_=chosen_assets(source_rows())
        print(json.dumps(paths,ensure_ascii=True))
    elif a.verify:print(json.dumps(verify(),indent=2))
    else:print(json.dumps(build(),indent=2))
