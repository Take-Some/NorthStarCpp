#!/usr/bin/env python3
"""Resolve original worldEntityNode visual components via .ent -> .app.

Authoring principle: exact world node transform, exact requested appearance,
exact visual component mesh, exact component local transform. Never silently
substitute another appearance or a proxy for unavailable source resources.
Animated/bone-bound components are reported, not guessed.
"""
from __future__ import annotations
from collections import Counter
import json
import math
from pathlib import Path

PROJECT=Path(__file__).resolve().parents[2]/"Projects/CyberpunkRendererBenchmark"
SECTORS=PROJECT/"benchmark_elcoyote_sectors"
ENTS=PROJECT/"cp77_entity_templates_raw"
APPS=PROJECT/"cp77_entity_appearances_raw"
ORIGIN=(-1260.774536,-981.771790,11.589195)
VISUAL_TYPES={"entMeshComponent","entPhysicalMeshComponent","entSkinnedMeshComponent"}
ONE=(0.,0.,0.,1.)

def ref_path(obj,extension):
    if not isinstance(obj,dict):return ""
    value=obj.get("DepotPath",{}).get("$value","")
    return value.replace("/","\\") if isinstance(value,str) and value.endswith(extension) else ""

def label(obj):
    return obj.get("$value","") if isinstance(obj,dict) else ""

def get_doc(root,ref,ext):
    path=root/Path(ref).with_suffix(ext+".json")
    if not path.is_file():return None
    return json.loads(path.read_text(encoding="utf8"))["Data"]["RootChunk"]

def qnorm(q):
    n=math.sqrt(sum(x*x for x in q))
    if n<1e-8 or not math.isfinite(n):raise ValueError("Invalid RED quaternion")
    return [x/n for x in q]

def quat(obj):
    if not isinstance(obj,dict):return list(ONE)
    return qnorm([float(obj.get(k,1. if k=="r" else 0.))
                  for k in ("i","j","k","r")])

def multiply(a,b):
    x,y,z,w=a
    u,v,t,s=b
    return qnorm([w*u+x*s+y*t-z*v,
                  w*v-x*t+y*s+z*u,
                  w*t+x*v-y*u+z*s,
                  w*s-x*u-y*v-z*t])

def rotate(q,v):
    x,y,z,w=q
    dx,dy,dz=v
    tx=2*(y*dz-z*dy)
    ty=2*(z*dx-x*dz)
    tz=2*(x*dy-y*dx)
    return [dx+w*tx+y*tz-z*ty,
            dy+w*ty+z*tx-x*tz,
            dz+w*tz+x*ty-y*tx]

def local_pose(component):
    trans=component.get("localTransform",{})
    # REDengine sometimes uses mesh components attached to a skeleton or slot;
    # these cannot be resolved as simple scene nodes.
    binding=component.get("parentTransform")
    if binding is not None and isinstance(binding,dict) and binding.get("$type") not in ("entTransformBinding",""):
        raise ValueError("Component is parent/bone bound")
    pos=trans.get("Position",{})
    xyz=[int(pos.get(k,{}).get("Bits",0))/131072. for k in "xyz"]
    return xyz,quat(trans.get("Orientation"))

def visual_components(template,appearance_name,stats):
    base=list(template.get("components",[]))
    # The source world node requests a specific entity appearance; the .ent
    # entry in turn names the real .app resource and appearance record.
    matching=[a for a in template.get("appearances",[])
              if label(a.get("appearanceName"))==appearance_name or
                 label(a.get("name"))==appearance_name]
    if not matching and appearance_name in ("","default"):
        preferred=label(template.get("defaultAppearance"))
        matching=[a for a in template.get("appearances",[])
                  if label(a.get("appearanceName"))==preferred]
    if not matching:
        stats["appearance_not_resolved"]+=1
        return base
    ref=ref_path(matching[0].get("appearanceResource"),".app")
    if not ref:
        stats["appearance_no_resource"]+=1
        return base
    app=get_doc(APPS,ref,".app")
    if app is None:
        stats["appearance_app_missing"]+=1
        return base
    name=label(matching[0].get("appearanceName"))
    variants=[a.get("Data",{}) for a in app.get("appearances",[])
              if label((a.get("Data") or {}).get("name"))==name]
    if len(variants)!=1:
        stats["appearance_variant_missing"]+=1
        return base
    stats["appearance_variant_exact"]+=1
    return base+variants[0].get("components",[])

def actor_visual_rows(source=SECTORS,origin=ORIGIN,radius=185.):
    rows=[]
    stats=Counter()
    cache={}
    for file in sorted(source.rglob("*.streamingsector.json")):
        doc=json.loads(file.read_text(encoding="utf8"))["Data"]["RootChunk"]
        nodes=doc.get("nodes",[])
        placements={}
        for i,node in enumerate(doc["nodeData"]["Data"]):
            placements.setdefault(int(node["nodeIdx"]),[]).append((i,node))
        for nodeid,record in enumerate(nodes):
            raw=record.get("Data",{})
            if raw.get("$type")!="worldEntityNode" or raw.get("isVisibleInGame",1)==0:
                continue
            stats["source_entity_nodes"]+=1
            ent=ref_path(raw.get("entityTemplate"),".ent")
            if not ent:
                stats["missing_template_ref"]+=1;continue
            if ent not in cache:cache[ent]=get_doc(ENTS,ent,".ent")
            template=cache[ent]
            if template is None:
                stats["source_ent_json_missing"]+=1;continue
            appearance=label(raw.get("appearanceName"))
            components=visual_components(template,appearance,stats)
            visual=[]
            for comp in components:
                if comp.get("$type") not in VISUAL_TYPES or comp.get("isEnabled",1)==0:
                    continue
                mesh=ref_path(comp.get("mesh"),".mesh")
                if not mesh:continue
                try:
                    cpos,cquat=local_pose(comp)
                except (ValueError,KeyError,TypeError):
                    stats["unresolved_component_binding"]+=1;continue
                visual.append((mesh,cpos,cquat,comp.get("$type"),label(comp.get("meshAppearance"))))
            if not visual:
                stats["entity_without_resolved_mesh_component"]+=1
                continue
            for instance_id,instance in placements.get(nodeid,[]):
                pos=instance["transform"]["position"]
                xyz=[float(pos[k]) for k in "XYZ"]
                if not all(math.isfinite(v) for v in xyz):continue
                if abs(xyz[0]-origin[0])>radius or abs(xyz[1]-origin[1])>radius or not -40<xyz[2]<150:
                    continue
                root_q=quat(instance["transform"].get("orientation",{}))
                scale=instance.get("scale",{"X":1,"Y":1,"Z":1})
                scale=[float(scale.get(k,1)) for k in "XYZ"]
                for component_index,(mesh,cpos,cquat,kind,mesh_appearance) in enumerate(visual):
                    offset=rotate(root_q,[cpos[k]*scale[k] for k in range(3)])
                    world_pos=[xyz[k]+offset[k] for k in range(3)]
                    rows.append({
                        "mesh":mesh,"node_type":"worldEntityNode",
                        "source_sector":file.name.removesuffix(".json"),
                        "source_node_idx":nodeid,
                        "source_instance_idx":instance_id,
                        "instance_slot":component_index,
                        "source_position":world_pos,
                        "source_orientation":multiply(root_q,cquat),
                        "source_scale":scale,
                        "source_entity_template":ent,
                        "source_entity_appearance":appearance,
                        "source_mesh_appearance":mesh_appearance,
                        "source_component_type":kind
                    })
    stats["source_visual_components"]=len(rows)
    stats["unique_visual_meshes"]=len({r["mesh"] for r in rows})
    return rows,dict(stats)

if __name__=="__main__":
    rows,report=actor_visual_rows()
    print(json.dumps(report,indent=2))
    print("Most frequent visual meshes",Counter(r["mesh"] for r in rows).most_common(12))
