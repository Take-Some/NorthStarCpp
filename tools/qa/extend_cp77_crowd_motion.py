#!/usr/bin/env python3
"""Add source-backed crowd locomotion candidates without replacing existing clips.
All channels use the existing verified RED4 woman_base importer.
No runtime state-machine changes and no claims of visual acceptance.
"""
from __future__ import annotations
import argparse, hashlib, json, os, sys, xml.etree.ElementTree as ET
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa import import_original_female_motion as m

YOUNG="fa_young_crowd_locomotion"
RELAXED="wa_gang_unarmed_locomotion_relaxed"
CANDIDATES={
 "crowd_idle_relaxed":(RELAXED,"idle_stand",True),
 "crowd_walk_start":(YOUNG,"idle_to_walk_0",False),
 "crowd_walk_stop":(YOUNG,"walk_to_idle_0",False),
 "crowd_walk_upstairs":(YOUNG,"walk_0_up_stairs",True),
 "crowd_walk_downstairs":(YOUNG,"walk_0_down_stairs",True),
 "crowd_walk_upslope":(YOUNG,"walk_0_up_slope",True),
 "crowd_walk_downslope":(YOUNG,"walk_0_down_slope",True),
 "crowd_turn_left":(RELAXED,"idle_to_idle_270",False),
 "crowd_turn_right":(RELAXED,"idle_to_idle_090",False),
}
def put(path,data):
    if path.exists() and path.read_bytes()==data:return
    tmp=path.with_name(path.name+".crowd_pending")
    tmp.write_bytes(data)
    os.replace(tmp,path)
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--apply",action="store_true")
    a=p.parse_args()
    names,rest=m.binder()
    sources={}; cooked={}; reports=[]; failures={}
    for alias,(package,clip,loop) in CANDIDATES.items():
        try:
            if package not in sources:sources[package]=m.checked_source(package,names)
            if loop:m.LOOPS.add(alias)
            blob,record=m.convert(alias,package,clip,sources[package],rest)
            if blob[:4]!=b"NEF8":raise ValueError("Invalid native YCD")
            cooked[alias]=blob; reports.append(record)
        except Exception as e:
            failures[alias]=str(e)
    if not cooked:raise RuntimeError(f"No source clips validated: {failures}")
    print(json.dumps({"verified":list(cooked),"rejected":failures,"applied":a.apply},ensure_ascii=False))
    if not a.apply:return
    library=ET.parse(m.CATALOG).getroot()
    existing={e.get("name"):e for e in library.findall("Animation")}
    for alias,blob in cooked.items():
        file=m.VAR/"animations"/(alias+".ycd")
        src=m.PREFIX+"/animations/"+alias+".ycd"
        if file.exists() and file.read_bytes()!=blob:raise ValueError("Refusing to replace different clip "+alias)
        if alias in existing and (existing[alias].get("source"),existing[alias].get("clip"))!=(src,alias):
            raise ValueError("Existing alias collision "+alias)
    for alias,blob in cooked.items():
        put(m.VAR/"animations"/(alias+".ycd"),blob)
        if alias not in existing:
            ET.SubElement(library,"Animation",name=alias,source=m.PREFIX+"/animations/"+alias+".ycd",clip=alias)
    ET.indent(library,space="  ")
    put(m.CATALOG,ET.tostring(library,encoding="utf8",xml_declaration=True)+b"\n")
    report={"schema":"northstar.cp77.crowd-motion-extension.v1","rig_sha256":m.sha(m.RIG),
            "clips":reports,"rejected":failures,"runtime_graph_integrated":False,"gpu_visual_verified":False}
    put(m.VAR/"crowd_motion_extension.json",(json.dumps(report,indent=2)+"\n").encode())
if __name__=="__main__":main()
