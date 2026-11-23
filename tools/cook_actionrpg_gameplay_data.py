#!/usr/bin/env python3
"""Cook actual UE ActionRPG table data into a validated immutable runtime catalog.

Original source:
  /Game/Abilities/DataTables/*.CurveTable
  /Game/Blueprints/Progression/WavesProgression.DataTable
  /Game/Input/*.InputAction
This is a DATA port, not interpreted Blueprint behavior. No key assignments
are invented when IMC_InputMappingContext is empty in the content-only export.
"""
from __future__ import annotations
from pathlib import Path
import hashlib,json,math,re,sys

ROOT=Path(__file__).resolve().parents[1]
PROJECT=ROOT.parent/"Projects"/"ActionRPG_NorthStar"
SRC=PROJECT/"migration"/"original_gameplay_data.json"
DEST=PROJECT/"assets"/"data"/"actionrpg_original_gameplay.json"
REPORT=PROJECT/"migration"/"gameplay_data_cook_report.json"
KNOWN_CURVE_ASSETS={
 "/Game/Abilities/DataTables/StartingStats":"startingStats",
 "/Game/Abilities/DataTables/AttackDamage":"attackDamage",
 "/Game/Abilities/DataTables/AttackDamage_Hammer":"attackDamageHammer",
 "/Game/Abilities/DataTables/AttackDamage_Sword":"attackDamageSword",
 "/Game/Abilities/DataTables/CT_PowerBoost":"powerBoost"
}

def cook():
    original=json.loads(SRC.read_text("utf-8"))
    if original.get("schema")!="northstar.unreal.gameplay_export.v1":
        raise ValueError("Bad original UE gameplay source schema")
    by_ref={x["path"]:x for x in original["assets"]}
    curves={}
    provenance={}
    for ref,alias in KNOWN_CURVE_ASSETS.items():
        asset=by_ref[ref]
        if asset["status"]!="exported" or not isinstance(asset.get("curve_json"),list):
            raise ValueError("Source curve was not exported: "+ref)
        table={}
        for record in asset["curve_json"]:
            name=record.get("Name")
            if not isinstance(name,str) or not re.fullmatch("[A-Za-z0-9_]{1,64}",name) or name in table:
                raise ValueError("Invalid or duplicate curve row: "+str(name))
            data={}
            for level,value in record.items():
                if level=="Name":continue
                if not re.fullmatch(r"[1-9][0-9]?",level):raise ValueError("Bad table level")
                number=float(value)
                if not math.isfinite(number):raise ValueError("Bad source numeric value")
                data[level]=number
            if sorted(int(x)for x in data)!=list(range(1,11)):
                raise ValueError("Every original table row must have 10 levels: "+ref+" / "+name)
            table[name]=data
        curves[alias]=table
        provenance[alias]=ref
    waves=by_ref["/Game/Blueprints/Progression/WavesProgression"]
    if waves.get("status")!="exported":raise ValueError("WavesProgression did not export")
    wave_data=[]
    for wave in waves["data_json"]:
        if not re.fullmatch(r"Wave_\d+",wave["Name"]):raise ValueError("Bad wave name")
        groups=[]
        for g in wave["SpawnGroup"]:
            # UE5.8 clone fails to resolve Blueprint enemy classes; the entries
            # are exported as "None". This is the count only, not actor identity.
            enemies=g["Enemies"]
            groups.append({"count":len(enemies),"unresolved_classes":True})
        wave_data.append({"name":wave["Name"],
                          "duration_seconds":float(wave["WaveTime"]),
                          "groups":groups})
    actions={}
    for item in original["assets"]:
        if item["class"]=="InputAction" and item["status"]=="loaded":
            actions[item["path"].split("/")[-1]]={
                "source_path":item["path"],"value_type":item["value_type"]}
    context=by_ref["/Game/Input/IMC_InputMappingContext"]
    mapping=context.get("mappings",[])
    result={
        "schema":"northstar.actionrpg.original_gameplay_data.v1",
        "source_engine":original["source_engine"],
        "original_curve_tables":provenance,
        "curves":curves,
        "wave_spawns":wave_data,
        "input_actions":actions,
        "input_mapping":{"source":context["path"],"mappings":mapping,
                         "assignments_verified":bool(mapping)},
        "source_data_only":True,
        "original_item_class_data_loaded":False,
        "original_enemy_blueprint_class_refs_loaded":False
    }
    DEST.parent.mkdir(parents=True,exist_ok=True)
    data=(json.dumps(result,sort_keys=True,ensure_ascii=False,
                     separators=(",",":"))+"\n").encode("utf-8")
    if DEST.exists() and DEST.read_bytes()!=data:
        raise FileExistsError("Refusing to overwrite a modified original gameplay catalog")
    if not DEST.exists():DEST.write_bytes(data)
    report={"schema":"northstar.actionrpg.gameplay_cook_report.v1",
            "native":str(DEST),"sha256":hashlib.sha256(data).hexdigest(),
            "tables":{key:len(value) for key,value in curves.items()},
            "waves":len(wave_data),"actions":len(actions),
            "input_binding_available":bool(mapping),
            "limitations":["Custom item class data unavailable in UE content-only copy",
                           "Blueprint enemy spawns resolved as None: wave counts only",
                           "Unreal EnhancedInput mapping context contains no confirmed mappings"]}
    REPORT.write_text(json.dumps(report,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
    return report

if __name__=="__main__":
    print(json.dumps(cook(),indent=2,ensure_ascii=False))
