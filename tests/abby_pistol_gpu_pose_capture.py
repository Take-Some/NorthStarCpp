"""Capture real D3D12 Player windows from an isolated AbbyPistolDemo QA copy.

Four stages: hip, ADS, aimed locomotion and reload. Does not modify the
original project. A screenshot is valid only if the native Player window
handle exists; never substitute the desktop/browser screenshot.
"""
from __future__ import annotations

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT.parent / "Projects" / "AbbyPistolDemo"
OUT = ROOT / "out" / "qa_pistol_pose" / "native_window"
PLAYER = ROOT / "out" / "build" / "northstarcpp_player.exe"
STAGES = [("hip", 9.0), ("ads", 16.0), ("locomotion", 22.0), ("reload", 25.8)]
QA = r"""
const PoseQA=NorthStar.modules.engine;
let age=0, lastStage="", firedForReload=false, reloadStarted=false, qaEquipped=false;
const originalMouse=PoseQA.Input.mouseDown;
PoseQA.Input.mouseDown=function(button) {
    return button===1 ? (age>=7 && age<25) : originalMouse.call(this,button);
};
PoseQA.Events.on("update",(dt)=>{
  age+=Math.max(0,Math.min(.15,Number(dt)||0));
  const stage=age<7?"hip":age<13?"ads":age<19?"locomotion":"reload";
  if(stage!==lastStage) {
    PoseQA.Logger.info("[POSE QA] stage="+stage+" age="+age.toFixed(2));
    lastStage=stage;
  }
  if(!qaEquipped && age>.3 && PoseQA.Engine.Weapon.get("demo.pistol")) {
    const item=PoseQA.Player.inventory.giveWeapon("demo.pistol");
    PoseQA.Player.inventory.equipWeapon(item.id);
    qaEquipped=true;
    PoseQA.Logger.info("[POSE QA] equipped="+item.id);
  }
  const body=PoseQA.Scene.findByName("SkeletalMesh");
  const weapon=PoseQA.Player.inventory.weapons.controller;
  if(PoseQA.Camera.mode?.()!=="first_person")
    PoseQA.Camera.setMode?.("first_person",0);
  if(body) {
    const ads=stage!=="hip";
    PoseQA.Scene.setVisualMode(body.index,"first_person_body",{
      forward:.52,drop:ads?.115:.24,right:ads?.063:.12,
      armPitch:0,ads,weaponReload:stage==="reload" &&
        Boolean(weapon?.reloading)
    });
  }
  if(stage==="locomotion") {
    PoseQA.Player.move(0,1);
    PoseQA.Camera.setAngles(Math.sin(age*1.8)*.3,0);
  } else {
    PoseQA.Player.move(0,0);
    PoseQA.Camera.setAngles(0,0);
  }
  if(stage==="reload" && weapon?.equipped) {
    if(!firedForReload) {
      firedForReload=Boolean(weapon.fire());
      PoseQA.Logger.info("[POSE QA] fireBeforeReload="+firedForReload);
    }
    if(firedForReload && !reloadStarted) {
      reloadStarted=Boolean(weapon.reload());
      PoseQA.Logger.info("[POSE QA] reloadStarted="+reloadStarted);
    }
  }
  if(age>27)PoseQA.engine?.session?.quit?.();
});
"""

CAPTURE_PS = r"""
param([int]$TargetPid,[string]$OutputPath)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class NativeCapture {
  [StructLayout(LayoutKind.Sequential)]
  public struct RECT { public int Left, Top, Right, Bottom; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hwnd, out RECT rect);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hwnd, int cmd);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hwnd);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hwnd, IntPtr after,
      int x, int y, int width, int height, uint flags);
}
'@
$p=Get-Process -Id $TargetPid -ErrorAction Stop
$h=$p.MainWindowHandle
if($h -eq [IntPtr]::Zero){throw "Player has no visible native window"}
$r=New-Object NativeCapture+RECT
if(-not [NativeCapture]::GetWindowRect($h,[ref]$r)){throw "GetWindowRect failed"}
$width=[Math]::Min(1600,[Math]::Max(1,$r.Right-$r.Left))
$height=[Math]::Min(1000,[Math]::Max(1,$r.Bottom-$r.Top))
if($width -lt 320 -or $height -lt 200){throw "Invalid Player window dimensions"}
try {
 [NativeCapture]::ShowWindow($h,9)|Out-Null
 [NativeCapture]::SetWindowPos($h,[IntPtr](-1),0,0,0,0,3)|Out-Null
 [NativeCapture]::SetForegroundWindow($h)|Out-Null
 Start-Sleep -Milliseconds 450
 if([NativeCapture]::GetForegroundWindow() -ne $h) {
   throw "Player is not the foreground window; screenshot invalid"
 }
 $bitmap=New-Object System.Drawing.Bitmap($width,$height)
 $graphics=[System.Drawing.Graphics]::FromImage($bitmap)
 try {
  $graphics.CopyFromScreen($r.Left,$r.Top,0,0,
    (New-Object System.Drawing.Size($width,$height)))
  $bitmap.Save($OutputPath,[System.Drawing.Imaging.ImageFormat]::Jpeg)
 } finally { $graphics.Dispose();$bitmap.Dispose() }
} finally {
 [NativeCapture]::SetWindowPos($h,[IntPtr](-2),0,0,0,0,3)|Out-Null
}
Write-Host "PLAYER_WINDOW_CAPTURED $width $height $OutputPath"
"""

def main() -> int:
    OUT.mkdir(parents=True, exist_ok=True)
    if not SOURCE.is_dir() or not PLAYER.is_file():
        print("Missing AbbyPistolDemo or northstarcpp_player.exe")
        return 2
    with tempfile.TemporaryDirectory(prefix="northstar-abby-pose-") as folder:
        base=Path(folder)
        project=base/"game"
        shutil.copytree(SOURCE,project)
        # Optional isolated axis experiment. Never edit the production XML.
        finger_axis=os.environ.get("POSE_FINGER_AXIS","").lower()
        if finger_axis in ("x","z"):
            relative=Path("characters/humanoid/variants/female_urban_01/animations/weapon_grips.xml")
            source_xml=ROOT/"engine/northstarcpp/resources/sharedAssets"/relative
            target_xml=project/"assets"/relative
            tree=ET.parse(source_xml)
            for hand in tree.iter("Hand"):
                for joint in hand.findall("Joint"):
                    bend=joint.get("y","0")
                    joint.set("y","0")
                    joint.set(finger_axis,bend)
            target_xml.parent.mkdir(parents=True,exist_ok=True)
            tree.write(target_xml,encoding="utf8",xml_declaration=True)
        mainjs=project/"assets/scripts/main.js"
        mainjs.write_text(mainjs.read_text("utf8")+"\n"+QA,encoding="utf8")
        (base/"local").mkdir()
        (base/"logs").mkdir()
        psfile=base/"capture.ps1"
        psfile.write_text(CAPTURE_PS,encoding="utf8")
        env=os.environ.copy()
        env.update({
            "LOCALAPPDATA":str(base/"local"),
            "NORTHSTARCPP_LOG_DIRECTORY":str(base/"logs"),
            "NORTHSTARCPP_RENDER_PROVIDER":"d3d12",
            "NORTHSTARCPP_PHYSICS_PROVIDER":"jolt",
            "NORTHSTARCPP_TRACE_ADS_VISIBILITY":"1"
        })
        cmd=[str(PLAYER),"--explore","--scene",
             str((project/"main.nscn").resolve()),"--shared-assets",
             str((ROOT/"engine/northstarcpp/resources/sharedAssets").resolve())]
        results=[]
        with (OUT/"player_stdout.log").open("wb") as so, \
             (OUT/"player_stderr.log").open("wb") as se:
            process=subprocess.Popen(cmd,cwd=PLAYER.parent,env=env,stdout=so,stderr=se)
            started=time.monotonic()
            try:
                for stage,at in STAGES:
                    to_sleep=at-(time.monotonic()-started)
                    if to_sleep>0:time.sleep(to_sleep)
                    if process.poll() is not None:
                        results.append({"stage":stage,"error":"Player exited","returncode":process.returncode})
                        break
                    target=OUT/(stage+".jpg")
                    run=subprocess.run(
                        ["powershell","-NoProfile","-ExecutionPolicy","Bypass",
                         "-File",str(psfile),str(process.pid),str(target)],
                        capture_output=True,text=True,errors="replace",timeout=15)
                    results.append({"stage":stage,"code":run.returncode,
                                    "stdout":run.stdout.strip(),"stderr":run.stderr.strip(),
                                    "file":str(target) if target.is_file() else None,
                                    "size":target.stat().st_size if target.is_file() else 0})
            finally:
                if process.poll() is None:
                    process.terminate()
                    try: process.wait(timeout=5)
                    except subprocess.TimeoutExpired: process.kill()
        qa_logs=[]
        for logfile in (base/"logs").rglob("*"):
            if logfile.is_file() and logfile.suffix.lower() in (".log",".txt"):
                qa_logs.extend(logfile.read_text("utf8",errors="replace").splitlines())
        result={"capture_results":results,
                "pose_events":[line.strip() for line in qa_logs if "[POSE QA]" in line][-40:],
                "player_exit":process.returncode,
                "player_stderr_tail":(OUT/"player_stderr.log").read_text(
                    "utf8",errors="replace")[-1300:]}
        (OUT/"report.json").write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding="utf8")
        print(json.dumps(result,ensure_ascii=False,indent=2))
        return 0 if len(results)==4 and all(x["code"]==0 for x in results) else 1

if __name__=="__main__":
    sys.exit(main())
