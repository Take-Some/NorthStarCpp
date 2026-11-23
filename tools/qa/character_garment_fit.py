"""Author-authored original RED4 skin exposure and garment underlayer masks."""
from __future__ import annotations
from tools.qa.build_female_urban_hd import Mesh

FITS={
 "formal_vest":{"exposed":[],"inner":"business_shirt","experimental":True},
 "lab_shirt":{"exposed":[],"inner":None,"experimental":True},
 "misty_blouse":{"exposed":[],"inner":None,"experimental":False},
 "casual_tank":{"exposed":[
   {"region":"stomach","y_min":1.090,"y_max":1.153},
   {"region":"hips","y_min":1.035,"y_max":1.089},
   {"region":"shoulders","abs_x_min":.152},
   {"region":"forearms"}],"inner":None,"experimental":False},
}
# QA-only clearances, in metres. These are not applied as mesh offsets.
FIT_QA = {
    "schema": "northstar.character.fit-qa.v1",
    "poses": ("idle", "walk", "run", "sprint", "turn_90", "turn_180", "transition"),
    "regions": ("shoulders", "chest", "elbows", "waist", "hips"),
    "frame_rates": (30, 60, 120),
    "max_penetration_m": 0.003,
    "max_jitter_m": 0.005,
}
FIT_PROFILES = {
    name: {
        "regionClearanceM": {region: 0.008 for region in FIT_QA["regions"]},
        "innerLayer": spec["inner"],
        "visualApproved": False,
    }
    for name, spec in FITS.items()
}

def validate_fit_profile(name):
    if name not in FIT_PROFILES:
        raise ValueError("Unknown garment profile: " + name)
    spec = FIT_PROFILES[name]
    if set(spec["regionClearanceM"]) != set(FIT_QA["regions"]):
        raise ValueError("Incomplete fit regions: " + name)
    if any(not 0 <= v <= .1 for v in spec["regionClearanceM"].values()):
        raise ValueError("Invalid clearance: " + name)
    if spec["innerLayer"] != FITS[name]["inner"]:
        raise ValueError("Mismatched garment inner layer: " + name)
    return spec

def evaluate_animation_qa(name, samples):
    """Check externally measured, per-pose penetration and jitter; no synthetic pass."""
    validate_fit_profile(name)
    seen = set()
    failures = []
    for sample in samples:
        key = (sample["pose"], int(sample["fps"]), sample["region"])
        if (key[0] not in FIT_QA["poses"] or
            key[1] not in FIT_QA["frame_rates"] or
            key[2] not in FIT_QA["regions"] or key in seen):
            raise ValueError("Invalid or duplicate QA sample: " + str(key))
        seen.add(key)
        penetration = float(sample["penetration_m"])
        jitter = float(sample["jitter_m"])
        if not (0 <= penetration < float("inf") and 0 <= jitter < float("inf")):
            raise ValueError("Non-finite/negative QA sample")
        if (penetration > FIT_QA["max_penetration_m"] or
            jitter > FIT_QA["max_jitter_m"]):
            failures.append(key)
    expected = {(pose, fps, region)
                for pose in FIT_QA["poses"]
                for fps in FIT_QA["frame_rates"]
                for region in FIT_QA["regions"]}
    missing = sorted(expected - seen)
    return {"garment": name, "passed": not missing and not failures,
            "measured": len(seen), "missing": missing, "failures": failures}

def triangle_mask(mesh, name, predicate, *, require_all_vertices=False):
    kept=[]
    for i in range(0,len(mesh.indices),3):
        tri=mesh.indices[i:i+3]
        points=[mesh.vertices[v][0] for v in tri]
        if require_all_vertices:
            keep=all(predicate(*point) for point in points)
        else:
            center=tuple(sum(point[axis] for point in points)/3
                         for axis in range(3))
            keep=predicate(*center)
        if keep:kept.extend(tri)
    if not kept:return None
    remap={};verts=[];indices=[]
    for i in kept:
        if i not in remap:
            remap[i]=len(verts);verts.append(mesh.vertices[i])
        indices.append(remap[i])
    return Mesh(name,mesh.slot,verts,indices,
        {**mesh.notes,"sourceTriangles":len(mesh.indices)//3,
         "visibleTriangles":len(indices)//3,"coverageMask":True})
def exposed_skin(name, raw):
    spec=FITS[name];result=[]
    for region in spec["exposed"]:
        key="skin_"+region["region"]+"_skinned"
        source=[x for x in raw if x.name==key]
        if len(source)!=1:raise ValueError("Missing original body region "+key)
        if not source[0].notes.get("sourceOriginalRED4BodyHql"):
            raise ValueError("Refusing mislabeled jacket geometry as body skin "+key)
        ymin=region.get("y_min",-10)
        ymax=region.get("y_max",10)
        xmin=region.get("abs_x_min",0)
        mesh=triangle_mask(source[0],
            "upper_exposed_skin_"+region["region"]+"_skinned",
            lambda x,y,z:ymin<=y<=ymax and abs(x)>=xmin,
            require_all_vertices=True)
        if mesh is None or len(mesh.indices)<9:
            raise ValueError("Empty coverage mask "+key)
        result.append(mesh)
    return result
def visible_inner_shirt(source):
    # Opaque vest covers central torso; retain sleeves, collar and V panel.
    result=triangle_mask(source,"upper_underlayer_business_0_skinned",
        lambda x,y,z:abs(x)>=.183 or y>=1.527 or
        (y>=1.325 and z>=.060 and abs(x)<=.062))
    if result is None or len(result.indices)<600:
        raise ValueError("Source vest inner sleeves unavailable")
    result.slot="inner_business_0"
    result.notes["native_material_ref"]=(
       "characters/humanoid/variants/female_corporate_01/"
       "materials/distinct_appearance.ymat@shirt_business_0")
    return result
def coverage_report(name,skin,inner):
    spec=FITS[name]
    return {"schema":"northstar.character.coverage-mask.v1",
       "garment":name,"exposedSkinRules":spec["exposed"],
       "coveredSkinRegions":sorted(
          {"chest","stomach","hips","shoulders","forearms"}-
          {r["region"] for r in spec["exposed"]}),
       "exposedSkinTriangles":{m.name:len(m.indices)//3 for m in skin},
       "innerSource":spec["inner"],
       "visibleInnerTriangles":{m.name:len(m.indices)//3 for m in inner},
       "originalUVWeightsRetained":True,
       "experimental":spec["experimental"],
       "gpuVisualVerified":False,
       "fitQA":{"schema":FIT_QA["schema"],"regionClearanceM":
                validate_fit_profile(name)["regionClearanceM"],
                "poses":list(FIT_QA["poses"]),
                "frameRates":list(FIT_QA["frame_rates"]),
                "maxPenetrationM":FIT_QA["max_penetration_m"],
                "maxJitterM":FIT_QA["max_jitter_m"],
                "measured":False,"passed":False}}
