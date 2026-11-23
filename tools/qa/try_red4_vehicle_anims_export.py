"""Export original RED4 vehicle animation GLBs read-only."""
import os,subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
BASE=ROOT.parent/"Tools/third_party/WolvenKitCLI"
CLI=BASE/"10.0.0-beta.1/WolvenKit.CLI.exe"
SOURCE=ROOT/"out/qa/vehicle_red4_original/raw/base/animations/vehicle"
CLIPS=[SOURCE/"special/v_mahir_mt28_coach/v_mahir_mt28_coach.anims",
       SOURCE/"standard/vehicle/v_standard25_mahir_supron.anims"]
DEST=ROOT/"out/qa/vehicle_red4_animation_export"
DEST.mkdir(parents=True,exist_ok=True)
env=os.environ.copy()
env["DOTNET_ROOT"]=env["DOTNET_ROOT_X64"]=str(BASE/"dotnet10")
for source in CLIPS:
    job=subprocess.run([str(CLI),"export",str(source),"-o",str(DEST),
      "-gp",r"C:\Games\Cyberpunk 2077","-v","Quiet"],
      env=env,capture_output=True,text=True,timeout=40)
    if job.returncode:raise RuntimeError(job.stderr[-1000:])
    output=DEST/(source.name+".glb")
    if not output.is_file():raise FileNotFoundError(output)
    print(output.name,output.stat().st_size)
