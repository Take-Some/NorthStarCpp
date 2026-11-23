"""Provider-owned D3D12 BMP readback from the live AbbyPistolDemo Player."""
import json,os,shutil,subprocess,sys,tempfile,time,struct
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tests"))
from abby_pistol_gpu_pose_capture import QA
stage=sys.argv[1] if len(sys.argv)>1 else "ads"
delay={"hip":2.5,"ads":9.5,"locomotion":15.5,"reload":19.7}[stage]
out=ROOT/"out/qa_pistol_pose/gpu"
out.mkdir(parents=True,exist_ok=True)
bmp=out/(stage+".bmp")
bmp.unlink(missing_ok=True)
with tempfile.TemporaryDirectory(prefix="northstar-live-gpu-") as t:
    temp=Path(t)
    game=temp/"game"
    shutil.copytree(ROOT.parent/"Projects/AbbyPistolDemo",game)
    main=game/"assets/scripts/main.js"
    qa=QA
    if os.environ.get("NORTHSTARCPP_QA_HIP_DROP"):
        value=float(os.environ["NORTHSTARCPP_QA_HIP_DROP"])
        if not .08<=value<=.24:raise ValueError("Hip drop out of range")
        qa=qa.replace("drop:ads?.115:.24","drop:ads?.115:"+str(value))
    main.write_text(main.read_text("utf8")+"\n"+qa,encoding="utf8")
    (temp/"logs").mkdir()
    (temp/"local").mkdir()
    env=os.environ.copy()
    env.update({
        "LOCALAPPDATA":str(temp/"local"),
        "NORTHSTARCPP_LOG_DIRECTORY":str(temp/"logs"),
        "NORTHSTARCPP_RENDER_PROVIDER":"d3d12",
        "NORTHSTARCPP_PHYSICS_PROVIDER":"jolt",
        "NORTHSTARCPP_QA_POSE_GPU_CAPTURE_BMP":str(bmp),
        "NORTHSTARCPP_QA_POSE_CAPTURE_AFTER_S":str(delay)})
    player=ROOT/"out/build/northstarcpp_player.exe"
    command=[str(player),"--explore","--scene",str((game/"main.nscn").resolve()),"--shared-assets",
        str((ROOT/"engine/northstarcpp/resources/sharedAssets").resolve())]
    with (out/(stage+".stdout.log")).open("wb") as so,(out/(stage+".stderr.log")).open("wb") as se:
        proc=subprocess.Popen(command,cwd=player.parent,env=env,stdout=so,stderr=se)
        start=time.monotonic()
        try:
            while time.monotonic()-start<delay+23:
                if bmp.is_file() and bmp.stat().st_size>54:break
                if proc.poll() is not None:break
                time.sleep(.25)
        finally:
            if proc.poll() is None:
                proc.terminate()
                try:proc.wait(timeout=5)
                except subprocess.TimeoutExpired:proc.kill()
    events=[]
    for logfile in (temp/"logs").rglob("*"):
        if logfile.is_file() and logfile.suffix.lower() in (".log",".txt"):
            events.extend(x for x in logfile.read_text("utf8",errors="replace").splitlines()
                if "[POSE QA]" in x)
    for stream in ('stdout','stderr'):
        path=out/(stage+'.'+stream+'.log')
        events.extend(x for x in path.read_text('utf8',errors='replace').splitlines()
            if '[POSE QA]' in x)
    events=list(dict.fromkeys(events))
    valid=bmp.is_file() and bmp.stat().st_size>54
    result={"stage":stage,"file":str(bmp),"size":bmp.stat().st_size if valid else 0,
        "gpu_capture":valid,"seen_stage":any("stage="+stage+" " in e for e in events),
        "reload_started":any("reloadStarted=true" in e for e in events),
        "events":events[-10:],"elapsed_seconds":round(time.monotonic()-start,2),
        "stderr_tail":(out/(stage+".stderr.log")).read_text("utf8",errors="replace")[-1100:]}
    if valid:
        header=bmp.open("rb").read(54)
        result["bmp_dims"]=struct.unpack_from("<ii",header,18)
        result["gpu_capture"]=header[:2]==b"BM" and result["bmp_dims"][0]>=320
    (out/(stage+".report.json")).write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding="utf8")
    print(json.dumps(result,ensure_ascii=False,indent=2))
    sys.exit(0 if result["gpu_capture"] and result["seen_stage"] and
        (stage!="reload" or result["reload_started"]) else 1)
