"""Run the bounded TimeCycle/Audio/Qt native smokes and write QA evidence.

Genuine executable exit codes, not inferred from compilation or file existence.
Does not launch the editor or mutate the packaged engine.
"""
from __future__ import annotations
import json
from pathlib import Path
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[2]
QA=ROOT/"out/qa/timecycle_nightcity"
SMOKES={
    "sky_environment":"northstarcpp_sky_environment_smoke.exe",
    "spatial_profiles":"northstarcpp_sky_environment_volumes_smoke.exe",
    "vfs_contract":"northstarcpp_sky_project_vfs_contract_smoke.exe",
    "nightcity_observer_traversal":"northstarcpp_sky_nightcity_traversal_smoke.exe",
    "ambient_queries":"northstarcpp_sky_ambient_queries_smoke.exe",
    "underwater_audio_pcm":"northstarcpp_audio_environment_mixer_smoke.exe",
    "qt_timeline_offscreen":"northstarcpp_sky_timecycle_qt_timeline_smoke.exe",
}
def main():
    QA.mkdir(parents=True,exist_ok=True)
    tests={}
    for name,executable in SMOKES.items():
        path=ROOT/"out/build"/executable
        if not path.is_file():
            tests[name]={"status":"NOT_BUILT","exe":executable}
            continue
        try:
            result=subprocess.run([str(path)],cwd=ROOT,
                capture_output=True,text=True,errors="replace",timeout=30)
            status="PASS" if result.returncode==0 else "FAIL"
            tests[name]={"status":status,"exit_code":result.returncode,
                         "stdout":result.stdout.strip()[-700:],
                         "stderr":result.stderr.strip()[-700:]}
        except subprocess.TimeoutExpired:
            tests[name]={"status":"TIMEOUT","exe":executable}
        print(name,tests[name]["status"],tests[name].get("stdout","")[:110])
    output={"tests":tests,
        "note":"Functional smokes only: not a shipping stability or visual-parity certification"}
    (QA/"milestone_smoke_results.json").write_text(
        json.dumps(output,indent=2,ensure_ascii=False),encoding="utf8")
    return 0 if all(test["status"]=="PASS" for test in tests.values()) else 2
if __name__=="__main__":
    sys.exit(main())
