#!/usr/bin/env python3
"""Verify exact original RED4 MLSetup-to-MLMask layer correspondence."""
from pathlib import Path
import json,hashlib,math
from tools.qa import cook_cp77_mass_wardrobe as m
from tools.qa import export_cp77_wardrobe_mlmasks as masks
def hashfile(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def ref(x):return x.get("DepotPath",{}).get("$value") if isinstance(x,dict) else None
def main():
 registry=json.loads((masks.OUT/"mask_registry.json").read_text("utf8"))
 bymask={x["depotPath"].lower():x for x in registry["masks"]}
 results=[]
 for meshref in {x["depotPath"] for x in m.source_entries()}:
  if "\\garment\\" not in meshref:continue
  mesh=m.data(m.xpath(meshref+".json"))
  app=mesh["appearances"][0]["Data"]
  name=app["chunkMaterials"][0]["$value"]
  entry=next(x for x in mesh["materialEntries"] if x["name"]["$value"]==name)
  if not entry["isLocalInstance"]:continue
  material=mesh["localMaterialBuffer"]["materials"][entry["index"]]
  bindings={k:ref(v) for row in material["values"] for k,v in row.items() if ref(v)}
  setup,mask=bindings.get("MultilayerSetup"),bindings.get("MultilayerMask")
  if not setup or not mask:continue
  original=bymask.get(mask.lower())
  if not original:raise ValueError("Unexported original mask "+mask)
  layers=m.data(m.xpath(setup+".json"))["layers"]
  if len(layers)!=len(original["layers"]):raise ValueError("MLMask/MLSetup layer mismatch")
  slots=[]
  for i,layer in enumerate(layers):
   image=Path(original["layers"][i]["path"])
   if not image.is_file() or hashfile(image)!=original["layers"][i]["sha256"]:raise ValueError("Source mask hash mismatch")
   template=ref(layer["material"]);template_path=m.xpath(template+".json")
   t=m.data(template_path);name=layer["colorScale"]["$value"]
   colors={v["n"]["$value"]:v["v"]["Elements"] for v in t.get("overrides",{}).get("colorScale",[])}
   tint=[1,1,1] if name in ("null","null_null") else colors.get(name)
   if tint is None:raise ValueError("Unresolved RED4 tint "+name)
   opacity=float(layer["opacity"]);tile=float(layer["matTile"])*float(t.get("tilingMultiplier",1))
   if not (0<=opacity<=1 and math.isfinite(tile) and tile>=0):raise ValueError("Invalid RED4 layer "+meshref+" #"+str(i)+" opacity="+str(opacity)+" uv="+str(tile))
   slots.append(dict(index=i,maskHash=hashfile(image),template=template,templateHash=hashfile(template_path),tint=tint,opacity=opacity,uvScale=tile,requiresUvPolicy=(tile==0),microblend=ref(layer.get("microblend"))))
  results.append(dict(mesh=meshref,mlsetup=setup,mlmask=mask,layers=slots))
  print("RED4_MATCH",Path(meshref).stem,len(slots))
 out=m.STAGE/"native/layer_correspondence.json";out.parent.mkdir(parents=True,exist_ok=True)
 out.write_text(json.dumps(dict(schema="northstar.cp77.layer_audit.v1",garments=results,verifiedLayers=sum(len(x["layers"]) for x in results),gpuParity=False),indent=2)+"\n","utf8")
 print("RED4_SOURCE_LAYER_AUDIT_PASS",len(results),sum(len(x["layers"]) for x in results))
if __name__=="__main__":main()
