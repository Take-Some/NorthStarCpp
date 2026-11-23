"""Populate Abby BlendSpace2D with measured YCD plant/lift event timing.

Uses the authored foot-contact sidecar and the actual YCD frame counts;
never invents a missing stance for an uncalibrated clip. Idempotent.
"""
import sys
from pathlib import Path
import xml.etree.ElementTree as ET
sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from tools.analysis.calibrate_endorphin_foot_contacts import load_clips

ROOT=Path(__file__).resolve().parents[2]
directory=ROOT/"engine/northstarcpp/resources/sharedAssets/characters/abby/animations"
if not (directory/"mm-explore.ycd.contacts.xml").exists():
    relocated=ROOT/"engine/northstarcpp/resources/sharedAssets/characters/tmp/abby/animations"
    if not (relocated/"mm-explore.ycd.contacts.xml").exists():
        raise SystemExit("Original Abby YCD contact sidecar missing; no output written")
    directory=relocated
    target=directory/"locomotion_2d.nagraph.xml"
    if not target.exists():
        canonical=ROOT/"engine/northstarcpp/resources/sharedAssets/characters/abby/animations/locomotion_2d.nagraph.xml"
        if not canonical.exists():
            raise SystemExit("Blend2D authored template missing; no output written")
        text=canonical.read_text(encoding="utf-8").replace(
            "characters/abby/animations/","characters/tmp/abby/animations/")
        target.write_text(text,encoding="utf-8")
graph=directory/"locomotion_2d.nagraph.xml"
contacts=ET.parse(directory/"mm-explore.ycd.contacts.xml").getroot()
contacts={e.get("name"):e for e in contacts.findall("Clip")}
import tools.analysis.calibrate_endorphin_foot_contacts as ycd_source
ycd_source.ASSETS=directory.parent
clips=ycd_source.load_clips()
doc=ET.parse(graph);root=doc.getroot()
states=root.find("States")
assert len(states)==1 and states[0].find("Blend2D") is not None
existing=root.find("Events")
if existing is not None:root.remove(existing)
events=ET.SubElement(root,"Events")
sample_names=[]
for point in root.findall(".//Blend2D/Point"):
    ref=point.get("ref")
    name=ref.split("@",1)[1]
    sample_names.append(name)
    clip=contacts.get(name)
    if clip is None:
        print("NO_CALIBRATION",name,"physically probed IK fallback")
        continue
    assert name in clips,("YCD source missing",name)
    total=max(1,clips[name][1]-1)
    for marker in clip.findall("Event"):
        frame=int(marker.get("frame"))
        phase=marker.get("phase");side=marker.get("chain")
        assert phase in ("plant","lift") and side in ("left","right")
        ET.SubElement(events,"Notify",
            name=f"ik.foot.{phase}:{side}",ref=ref,
            at=format(max(0.,min(1.,frame/total)),".8f"))
assert len(sample_names)==len(set(sample_names))==14
assert len(events)<512
ET.indent(doc,space="  ")
doc.write(graph,encoding="utf-8",xml_declaration=True)
print("BLENDSPACE_CONTACTS",len(sample_names),"sources",len(events),"verified markers")
