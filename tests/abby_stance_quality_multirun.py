"""Repeated acceptance gate for genuine Abby sole contacts in native Player.

Reports real grounded duty and full-foot p95/max per run. A tiny sample
of successful planted frames must not masquerade as "zero foot sliding".
No production assets are modified; test makes isolated AbbyPistolDemo copies.
"""
from __future__ import annotations
import argparse,json,statistics,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
RUN=ROOT/"tests/abby_real_motion_foot_slip_acceptance.py"

def run(player:Path,sidecar:Path|None,repeats:int):
    rows=[]
    for repeat in range(repeats):
        command=[sys.executable,str(RUN),str(player.resolve())]
        if sidecar:command.append(str(sidecar.resolve()))
        child=subprocess.run(command,cwd=ROOT,stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,text=True,errors="replace",timeout=85)
        if child.returncode!=0:
            raise RuntimeError("Native Player run failed: "+child.stderr[-2800:])
        lines=[x.strip() for x in child.stdout.splitlines() if
               x.strip().startswith("{")]
        if not lines:raise RuntimeError("No measured Player foot telemetry")
        row=json.loads(lines[-1])["sole"]
        rows.append(row)
        print("RUN",repeat+1,"planted",row["actual_planted_duty"],
              "heel_p95",row["heel_slip_p95_m"],
              "toe_p95",row["toe_slip_p95_m"],flush=True)
    thresholds={
        "actual_planted_duty":(0.35,">="),
        "stance_and_near_duty":(0.25,">="),
        "heel_slip_p95_m":(0.03,"<="),
        "toe_slip_p95_m":(0.03,"<="),
        "heel_slip_max_m":(0.075,"<="),
        "toe_slip_max_m":(0.075,"<=")}
    violations=[]
    for index,row in enumerate(rows):
        for name,(bound,kind) in thresholds.items():
            good=(row[name]>=bound if kind==">=" else row[name]<=bound)
            if not good:
                violations.append({"run":index+1,"metric":name,
                    "observed":row[name],"required":f"{kind}{bound}"})
    result={
       "schema":"northstar.abby.sole_multirun_quality.v1",
       "status":"PASS" if not violations else "NOT_ACCEPTED",
       "runs":repeats,"source_sidecar":str(sidecar) if sidecar else "production",
       "thresholds":thresholds,"violations":violations,"measurements":rows,
       "median":{k:round(statistics.median(row[k] for row in rows),5)
         for k in thresholds}}
    print(json.dumps(result,ensure_ascii=False,indent=2))
    return result

if __name__=="__main__":
    ap=argparse.ArgumentParser()
    ap.add_argument("--player",type=Path,default=ROOT/"out/build/northstarcpp_player.exe")
    ap.add_argument("--sidecar",type=Path)
    ap.add_argument("--repeats",type=int,default=3)
    ap.add_argument("--report",type=Path,
      default=ROOT/"out/build/abby_stance_multirun_quality.json")
    opts=ap.parse_args()
    if not 2<=opts.repeats<=8:ap.error("Repeat count outside [2,8]")
    result=run(opts.player,opts.sidecar,opts.repeats)
    opts.report.parent.mkdir(parents=True,exist_ok=True)
    opts.report.write_text(json.dumps(result,ensure_ascii=False,indent=2)+"\n",
                           encoding="utf8")
    if result["status"]!="PASS":raise SystemExit(2)
