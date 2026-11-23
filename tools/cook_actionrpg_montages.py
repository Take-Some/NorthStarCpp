#!/usr/bin/env python3
"""Cook original Unreal AnimMontage segments and 140 AnimNotify timestamps.
Original .uassets are checksum-verified; no timing guessing.
"""
import hashlib,json,math
from pathlib import Path
R=Path(__file__).resolve().parents[1]
B=R.parent/"Projects"
P=B/"ActionRPG_NorthStar"
SOURCE=B/"ActionRPG_UE5-main/Content"
PROBE=P/"migration/original_montage_events.json"
OUT=P/"assets/data/actionrpg_original_montages.json"
REPORT=P/"migration/original_montage_cook_report.json"
def run():
 raw=json.loads(PROBE.read_text('utf8'))
 originals=[]
 unresolved=[]
 total=0
 for entry in raw["montages"]:
  ref=entry["source"]
  source=SOURCE/(ref.removeprefix("/Game/")+".uasset")
  if hashlib.sha256(source.read_bytes()).hexdigest()!=entry["original_sha256"]:
   raise ValueError("Original Unreal montage changed: "+ref)
  if entry.get("status")!="loaded" or not 0<entry["length_seconds"]<30:
   raise ValueError("Original UE montage timing unavailable: "+ref)
  duration=float(entry["length_seconds"])
  events=[]
  for event in entry["notifies"]:
   name=event.get("notify_name","")
   start=float(event["get_anim_notify_event_trigger_time"])
   span=float(event["get_anim_notify_event_duration"])
   if not(-.001<=start<=duration+.002) or not 0<=span<30:
    raise ValueError("Source AnimNotify invalid time "+ref+"/"+name)
   events.append({"name":name,"source_seconds":start,
                  "begin":max(0.,start),"duration":span,
                  "end":max(0.,start)+span,
                  "notify":event.get("notify","None"),
                  "notify_state_class":event.get("notify_state_class","None")})
  events.sort(key=lambda e:(e["begin"],e["name"]))
  clips=[]
  for slot in entry["segments"]:
   for segment in slot.get("segments",[]):
    original=segment["anim_reference"].split(".",1)[0]
    logical="animations/unreal/"+original.removeprefix("/Game/")+".ycd"
    name=Path(logical).stem
    native=logical+"@"+name if (P/"assets"/logical).is_file() else None
    if not native:unresolved.append({"montage":ref,"animation":original})
    start=float(segment["start_pos"])
    begin=float(segment["anim_start_time"])
    end=float(segment["anim_end_time"])
    rate=float(segment["anim_play_rate"])
    loops=int(segment["looping_count"])
    if not all(math.isfinite(x) for x in (start,begin,end,rate)) or not end>begin or loops<1 or rate<=0:
     raise ValueError("Invalid source montage segment "+ref)
    clips.append({"source_anim_sequence":original,"native_ycd":native,
     "slot":slot.get("slot_name","DefaultSlot"),
     "start":start,"original_trim_start":begin,"original_trim_end":end,
     "play_rate":rate,"looping_count":loops})
  originals.append({"source":ref,"name":Path(ref).name,
   "original_sha256":entry["original_sha256"],"duration":duration,
   "sections":entry.get("section_names",[]),"segments":clips,"notifies":events})
  total+=len(events)
 if len(originals)!=20 or total!=140:raise ValueError("Source 20 montage / 140 notify inventory changed")
 data={"schema":"northstar.actionrpg.original_montage_event_timing.v1",
  "all_source_montages":20,"all_original_notifies":total,
  "original_timing_exact":True,"original_notify_blueprint_execution_ported":False,
  "montages":originals}
 OUT.write_text(json.dumps(data,ensure_ascii=False,indent=2)+"\n","utf8")
 REPORT.write_text(json.dumps({"source_montages":20,"notifies":total,
   "unresolved_native_segments":unresolved,
   "limitations":["Original Blueprint AnimNotifyState body not ported",
    "Montage section graph transitions not yet extracted"]},ensure_ascii=False,indent=2)+"\n","utf8")
 print(json.dumps({"source_montages":20,"original_notify_events":total,
    "missing_ycd_segments":len(unresolved),"report":str(REPORT)},ensure_ascii=False))
if __name__=="__main__":run()
