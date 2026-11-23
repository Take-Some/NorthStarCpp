#!/usr/bin/env python3
"""Rebuild/verify optional NorthStar engine.network.connection C-ABI DLL.

Build deliberately separate from the editor target (which may be running and
file-locked). Stages a temporary DLL and validates the exported C ABI before
replacing the installed DLL. Native V8/gameplay code stays in the engine API.
"""
from __future__ import annotations
import argparse
import ctypes
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
from datetime import datetime,timezone

ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/"engine"/"northstarcpp"/"modules"/"network"/"network_connection.cpp"
HEADERS=ROOT/"engine"/"northstarcpp"/"modules"/"api"/"include"
BIN=ROOT/"out"/"build"
TARGET=BIN/"network_connection.dll"

class Module(ctypes.Structure):
    _fields_=[("size",ctypes.c_uint32),("host_abi",ctypes.c_uint32),
              ("capability",ctypes.c_char_p),("provider",ctypes.c_char_p),
              ("version",ctypes.c_char_p),("api_version",ctypes.c_uint32),
              ("api_size",ctypes.c_uint32),("api",ctypes.c_void_p),
              ("last_error",ctypes.c_void_p)]

def inspect_binary(file:Path) ->dict:
    if not file.is_file():raise FileNotFoundError(file)
    dll=ctypes.WinDLL(str(file))
    getter=dll.northstar_module_query
    getter.argtypes=[ctypes.c_uint32,ctypes.c_char_p,ctypes.c_uint32]
    getter.restype=ctypes.POINTER(Module)
    value=getter(1,b"engine.network.connection",0x53564301)
    if not value or value.contents.api_size<32 or not value.contents.api:
        raise RuntimeError("DLL not compatible with NorthStar ScriptService ABI")
    return {"capability":value.contents.capability.decode(),
            "provider":value.contents.provider.decode(),
            "version":value.contents.version.decode()}

def build(compiler:Path)->dict:
    if not compiler.is_file():raise FileNotFoundError(compiler)
    BIN.mkdir(parents=True,exist_ok=True)
    staging=BIN/"network_connection.staging.dll"
    if staging.exists():staging.unlink()
    args=[str(compiler),"-std=c++20","-O1","-shared",
          "-DNORTHSTARCPP_MODULE_BUILD","-static-libstdc++","-static-libgcc",
          "-I"+str(HEADERS),str(SOURCE),"-lws2_32","-o",str(staging)]
    command=subprocess.run(args,cwd=ROOT,capture_output=True,text=True,
                           errors="replace",timeout=80)
    if command.returncode:
        raise RuntimeError("NorthStar network plugin compilation failed:\n"+
                           command.stderr[-7000:])
    # On Windows LoadLibrary locks the staged DLL, making os.replace fail.
    # Check its PE export table with objdump, then validate the ABI on the
    # installed file after the atomic replacement.
    objdump=compiler.parent/"objdump.exe"
    check=subprocess.run([str(objdump),"-p",str(staging)],
                         capture_output=True,text=True,errors="replace",timeout=15)
    if check.returncode or "northstar_module_query" not in check.stdout:
        raise RuntimeError("Network DLL has no northstar_module_query C ABI export")
    stamp=datetime.now(timezone.utc).strftime("%Y%m%d_%H%M%S")
    if TARGET.exists():
        dest=BIN/"backups"/f"network_connection_pre_rebuild_{stamp}.dll"
        dest.parent.mkdir(parents=True,exist_ok=True)
        shutil.copy2(TARGET,dest)
    # An actively loaded DLL is locked on Windows; fail without touching it.
    try:os.replace(staging,TARGET)
    except PermissionError as exc:
        raise RuntimeError("Network plugin DLL currently loaded by Player; close Player first") from exc
    return {"built":str(TARGET),"bytes":TARGET.stat().st_size,
            "abi":inspect_binary(TARGET)}

if __name__=="__main__":
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--build",action="store_true")
    ap.add_argument("--compiler",type=Path,
                    default=Path(r"C:\msys64\mingw64\bin\g++.exe"))
    x=ap.parse_args()
    output=build(x.compiler) if x.build else {
        "installed":str(TARGET),"abi":inspect_binary(TARGET)}
    print(json.dumps(output,indent=2))
