#!/usr/bin/env python3
"""Inventory vehicle mesh reuse and source LOD without assuming GPU instancing."""
from __future__ import annotations
import json,collections,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.audit_vehicle_scene_bindings import scene_entities
from tools.qa.restore_supron_materials import MODELS,meta
ASSETS=ROOT.parent/"Projects/VehicleSystemsTest/assets"
def run():
    seen=scene_entities()
    refs=collections.Counter(ref for e in seen.values()
        for ref in e["models"] if ref.startswith("models/mahir_mt28/") or
                              ref.startswith("models/mahir_supron/"))
    source_lod=collections.Counter()
    for source in MODELS.glob("*.ydr"):
        source_lod[str(meta(source).get("lod","unknown"))]+=1
    repetitions={k:n for k,n in refs.items() if n>1}
    return {"schema":"northstar.vehicle.lod-instance-audit.v1",
      "sourceSupronLODMetadata":dict(source_lod),
      "sceneVehicleDrawableCount":sum(refs.values()),
      "uniqueVehicleMeshReferences":len(refs),
      "reusedNativeMeshReferences":dict(sorted(repetitions.items())),
      "gpuInstanceSubmissionVerified":False,
      "runtimeMemoryResidencyMeasured":False,
      "sourceLODVisualParityVerified":False,
      "dynamicTrafficBenchmarkCompleted":False}
if __name__=="__main__":
    report=run()
    out=ROOT/"out/qa/vehicle_lod_instance_audit.json"
    out.parent.mkdir(parents=True,exist_ok=True)
    out.write_text(json.dumps(report,indent=2)+"\n","utf8")
    print(json.dumps(report,indent=2))
