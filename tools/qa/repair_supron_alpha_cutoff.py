#!/usr/bin/env python3
"""Repack only previously verified generated Supron YMAT with correct alpha modes.

A source-backed repair: refuses to touch customized files. Backups go outside
the game project and the existing mesh/texture data is never changed.
"""
from __future__ import annotations
import argparse,hashlib,json,os,shutil,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.restore_supron_materials import MODELS,MATERIALS,meta,material_xml,sha,run
from tools.pack_native_ymat import build_ymat
REPORT=ROOT/"out/qa/supron_material_reconstruction.json"
BACKUP=ROOT/"out/qa/supron_material_backups"
def candidates():
    old=json.loads(REPORT.read_text("utf8"))
    expected={entry["mesh"]:entry["materialSHA256"]
              for entry in old["components"]}
    jobs=[]
    for mesh in sorted(MODELS.glob("*.ydr")):
        slots=meta(mesh).get("material_slots",[])
        if len(slots)!=1:raise ValueError("Ambiguous source material "+mesh.name)
        xml,refs=material_xml(slots[0])
        native=build_ymat(xml)
        target=MATERIALS/(mesh.stem+".ymat")
        xmlpath=target.with_suffix(".ymat.xml")
        previous=target.read_bytes()
        oldxml=xmlpath.read_bytes()
        if sha(previous)!=expected.get(mesh.name):
            raise ValueError("Existing native material modified by user "+mesh.name)
        if build_ymat(oldxml)!=previous:
            raise ValueError("Existing XML/native mismatch "+mesh.name)
        jobs.append((mesh,target,xmlpath,previous,oldxml,native,xml))
    return jobs
def repair(apply):
    jobs=candidates() # Strict preflight of ALL material files before mutation.
    changes=sum(old!=new for _,_,_,old,_,new,_ in jobs)
    if apply and changes:
        BACKUP.mkdir(parents=True,exist_ok=True)
        for mesh,target,xmlpath,old,oldxml,new,newxml in jobs:
            if old==new:continue
            key=sha(old)[:16]
            for current,body in ((target,old),(xmlpath,oldxml)):
                backup=BACKUP/(current.name+"-"+key+".backup")
                if backup.exists() and backup.read_bytes()!=body:
                    raise ValueError("Existing backup conflict: "+str(backup))
                if not backup.exists():backup.write_bytes(body)
            for current,body in ((target,new),(xmlpath,newxml)):
                temp=current.with_name(current.name+".source_repack_tmp")
                if temp.exists():raise FileExistsError(temp)
                try:
                    temp.write_bytes(body)
                    if temp.read_bytes()!=body:raise IOError("Repack write mismatch")
                    os.replace(temp,current)
                finally:
                    temp.unlink(missing_ok=True)
        run() # refresh manifest SHA for both native and imported materials.
    return {"sourceModels":len(jobs),"materialsChanged":changes,
            "applied":bool(apply),"preservedExistingCustomizations":True,
            "originalREDengineShaderParity":False}
if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--apply",action="store_true")
    args=parser.parse_args()
    print(json.dumps(repair(args.apply),indent=2))
