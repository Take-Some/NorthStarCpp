#!/usr/bin/env python3
"""Capture the actual Vehicle Systems Lab on the Windows NorthStar player.

Spawns only a dedicated Player child; exits it cleanly and writes QA logs.
Never touches an existing editor or player process.
"""
import importlib.util,os,subprocess,sys,time,ctypes
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
THIS=Path(__file__).parent/"capture_fps_qa.py"
spec=importlib.util.spec_from_file_location("northstar_capture",THIS)
mod=importlib.util.module_from_spec(spec);sys.modules[spec.name]=mod;spec.loader.exec_module(mod)
lab=ROOT.parent/"Projects/VehicleSystemsTest"
player=ROOT/"out/build/northstarcpp_player.exe"
out=lab/"docs"
out.mkdir(parents=True,exist_ok=True)
log=out/"render_qa.log"
def player_window(pid):
    from ctypes import wintypes
    found=[]
    CB=ctypes.WINFUNCTYPE(wintypes.BOOL,wintypes.HWND,wintypes.LPARAM)
    def cb(hwnd,_):
        process=wintypes.DWORD()
        mod.u.GetWindowThreadProcessId(hwnd,ctypes.byref(process))
        if process.value==pid:
            title=ctypes.create_unicode_buffer(300)
            classname=ctypes.create_unicode_buffer(300)
            mod.u.GetWindowTextW(hwnd,title,300)
            mod.u.GetClassNameW(hwnd,classname,300)
            if mod.u.IsWindowVisible(hwnd):
                found.append((hwnd,title.value,classname.value))
        return True
    callback=CB(cb)
    mod.u.EnumWindows(callback,0)
    return found
env=os.environ.copy()
env["NORTHSTARCPP_RENDER_PROVIDER"]="d3d12"
env["NORTHSTARCPP_PHYSICS_PROVIDER"]="jolt"
env["NORTHSTARCPP_LOG_DIRECTORY"]=str(out/"logs")
cmd=[str(player),"--explore","--scene",str(lab/"main.nscn"),
     "--shared-assets",str(ROOT/"engine/northstarcpp/resources/sharedAssets")]
with log.open("wb") as stream:
    proc=subprocess.Popen(cmd,cwd=ROOT,stdout=stream,stderr=subprocess.STDOUT,
                          env=env,creationflags=subprocess.CREATE_NEW_PROCESS_GROUP)
    hwnd=None
    try:
        for _ in range(75):
            if proc.poll() is not None:
                raise RuntimeError("Player exited "+str(proc.returncode))
            visible=player_window(proc.pid)
            game=[v for v in visible if v[2]=="NorthStarCppWindow"]
            if game:
                hwnd=game[0][0]
                print("WINDOWS",[(v[1],v[2]) for v in visible],flush=True)
                break
            time.sleep(.1)
        if not hwnd:
            print("OTHER WINDOWS",[(v[1],v[2],int(v[0])) for v in visible],flush=True)
            raise RuntimeError("No rendered Player HWND")
        time.sleep(4)
        # Ensure the actual swapchain window, never the process console, is
        # the foremost surface for this screenshot, then restore z-order.
        mod.u.SetWindowPos(hwnd,-1,0,0,0,0,0x0003)
        time.sleep(.7)
        try:frame,w,h=mod.capture(hwnd,1280)
        finally:mod.u.SetWindowPos(hwnd,-2,0,0,0,0,0x0003)
        target=out/"render_qa.png"
        target.write_bytes(frame)
        print("CAPTURED",w,h,len(frame),target)
    finally:
        if proc.poll() is None:
            if hwnd:mod.u.PostMessageW(hwnd,0x0010,0,0)
            try:proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                proc.terminate()
                try:proc.wait(timeout=3)
                except subprocess.TimeoutExpired:proc.kill()
    report=log.read_text("utf8",errors="replace")
    interesting=[line for line in report.splitlines() if any(x in line.lower()
        for x in ("script.","sky.config","error","failure","warning","v8","invalid","fatal","asset missing"))]
    for line in interesting[-65:]:print(line[:440])
    print("PLAYER_EXIT",proc.returncode)
