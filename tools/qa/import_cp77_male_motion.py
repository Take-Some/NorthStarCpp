"""Cook original male locomotion for each native RED4 rig; no model admission."""
from pathlib import Path
import json, shutil, sys, xml.etree.ElementTree as ET
from tools.qa import import_original_female_motion as m
SH=m.SH
SOURCE=m.ROOT.parent/"TMP/CP77MalePopulation"
CONFIG={"male_base":("man_base","ma_gang_unarmed_locomotion_relaxed"),"male_large":("man_big","mb_gang_unarmed_locomotion_relaxed")}
CLIPS={"idle":("idle_stand",True),"walk":("walk_0",True),"walk_backward":("walk_180",True),"run":("sprint_0",True),"walk_start":("idle_to_walk_0",False),"walk_stop":("walk_to_idle_0",False),"walk_upstairs":("walk_0_up_stairs",True),"walk_downstairs":("walk_0_down_stairs",True),"turn_left":("idle_to_idle_270",False),"turn_right":("idle_to_idle_090",False)}
def main():
    apply="--apply" in sys.argv
    report={}
    for rig,(depot,pkg) in CONFIG.items():
        prefix="characters/humanoid/"+rig
        ymt=SH/"characters/humanoid/skeletons"/(rig+".ymt")
        for ext in (".anims",".anims.json"):
            src=list((SOURCE/"base").rglob(pkg+ext))
            assert len(src)==1,pkg+ext
            dst=SOURCE/(pkg+ext)
            if not dst.exists():shutil.copy2(src[0],dst)
            assert dst.read_bytes()==src[0].read_bytes(),dst
        names,rest=m.binder(ymt)
        data=m.checked_source(pkg,names,SOURCE,ymt,"base\\characters\\base_entities\\"+depot+"\\"+depot+".rig")
        output={};records=[];rejected={}
        for alias,(clip,loop) in CLIPS.items():
            try:
                b,rec=m.convert(alias,pkg,clip,data,rest,prefix=prefix,loop=loop)
                output[alias]=b;records.append(rec)
            except Exception as e:rejected[alias]=str(e)
        if not {"idle","walk"}<=output.keys():raise ValueError(str(rejected))
        folder=SH/prefix/"animations"
        lib=ET.Element("AnimationLibrary",version="1",character=rig)
        for alias,b in output.items():
            ET.SubElement(lib,"Animation",name=alias,source=prefix+"/animations/"+alias+".ycd",clip=alias)
            if apply:
                folder.mkdir(parents=True,exist_ok=True)
                dst=folder/(alias+".ycd")
                if dst.exists() and dst.read_bytes()!=b:raise ValueError("Existing nonmatching asset "+str(dst))
                if not dst.exists():dst.write_bytes(b)
        ET.indent(lib,space="  ")
        if apply:(folder/"animations.xml").write_bytes(ET.tostring(lib,encoding="utf8",xml_declaration=True)+b"\n")
        report[rig]={"rig_sha256":m.sha(ymt),"source_rig":depot,"clips":records,"rejected":rejected,"model_admitted":False,"gpu_verified":False}
        print(rig,"PASS",len(records),"rejected",rejected)
    if apply:(SH/"characters/humanoid/male_motion_import.json").write_text(json.dumps(report,indent=2)+"\n",encoding="utf8")
if __name__=="__main__":main()
