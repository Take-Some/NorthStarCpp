#!/usr/bin/env python3
"""Export actual RED4 MLMask channels for source-backed wardrobe materials.

Each mask stays in an isolated directory to avoid WolvenKit basename collisions.
All PNG layer indices are preserved; failures never pass silently.
"""
from __future__ import annotations
import hashlib,json,os,subprocess,struct
from pathlib import Path
from tools.qa import recover_cp77_wardrobe_dependencies as dep
OUT=dep.STAGE/"mask_exports/verified"
CLI=dep.TOOL/"10.0.0-beta.1/WolvenKit.CLI.exe"
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def run():
    meta=json.loads((dep.STAGE/"material_dependencies.json").read_text("utf8"))
    sources=[x for x in meta["dependencies"] if x["depotPath"].endswith(".mlmask")
             and not x["depotPath"].startswith("engine\\")]
    env=dict(os.environ,DOTNET_ROOT=str(dep.TOOL/"dotnet10"),
             DOTNET_ROOT_X64=str(dep.TOOL/"dotnet10"))
    results=[]
    for item in sorted(sources,key=lambda x:x["depotPath"]):
        source=dep.STAGE/"raw"/Path(item["depotPath"])
        if not source.is_file() or sha(source)!=item["sourceSha256"]:
            raise ValueError("RED4 mask source changed "+item["depotPath"])
        slug=source.stem
        stage=OUT/(sha(source)[:14])
        stage.mkdir(parents=True,exist_ok=True)
        masklist=stage/(slug+".masklist")
        if not masklist.is_file():
            p=subprocess.run([str(CLI),"export",str(source),"-o",str(stage),
                "-gp",str(dep.GAME),"--uext","png","-v","Quiet"],
                env=env,capture_output=True,text=True,errors="replace",timeout=100)
            if p.returncode or not masklist.is_file():
                raise RuntimeError("Original mask export failed: "+slug+" "+p.stdout[-900:])
        names=[x.strip() for x in masklist.read_text("utf-8-sig").splitlines() if x.strip()]
        if not names:raise ValueError("Empty MLMask: "+slug)
        images=[]
        for idx,name in enumerate(names):
            rel=Path(name)
            if rel.is_absolute() or ".." in rel.parts:raise ValueError("Unsafe mask path")
            path=stage/rel
            if not path.is_file():raise FileNotFoundError(path)
            header=path.read_bytes()[:24]
            if header[:8]!=b"\x89PNG\r\n\x1a\n":raise ValueError("Mask not PNG: "+str(path))
            width,height=struct.unpack(">II",header[16:24])
            if width<=0 or height<=0:raise ValueError("Invalid mask image geometry")
            images.append(dict(index=idx,path=str(path),width=width,height=height,
                               sha256=sha(path)))
        results.append(dict(depotPath=item["depotPath"],sourceSha256=sha(source),
                            masklistSha256=sha(masklist),layerCount=len(images),
                            layers=images))
        print("RED4_MASK_EXPORT",slug,len(images),flush=True)
    data={"schema":"northstar.cp77.wardrobe.mlmasks.v1",
          "originalMaskCount":len(results),"masks":results,
          "gpuCompositingVerified":False}
    dest=OUT/"mask_registry.json";dest.write_text(json.dumps(data,indent=2)+"\n","utf8")
    print("MLMASK_EXPORT_PASS",len(results),"slices",sum(x["layerCount"] for x in results))
if __name__=="__main__":run()
