"""Compose RED4 primary and authored deformation rig, retaining primary YCD indices."""
from pathlib import Path
import json,math,hashlib,sys,xml.etree.ElementTree as ET
from tools.qa import build_female_urban_hd as hd
from tools.qa.import_cp77_humanoid_rigs import decode,trs
ROOT=hd.ROOT;SH=hd.SHARED;SOURCE=ROOT.parent/"TMP/CP77MalePopulation/base"
RIG=SH/"characters/humanoid/skeletons"
FIELDS=("tx","ty","tz","qx","qy","qz","qw","sx","sy","sz")
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def qinv(q):return (-q[0],-q[1],-q[2],q[3])
def normalize(q):
    length=math.sqrt(sum(x*x for x in q))
    return tuple(x/length for x in q)
def world_pose(rows):
    out=[]
    for parent,a in rows:
        p,q=a[:3],normalize(a[3:7])
        if max(abs(v-1.) for v in a[7:])>1e-4:raise ValueError("Nonunit source bind scale")
        if parent>=0:
            pp,pq=out[parent];v=hd.rotate(pq,p)
            p=tuple(pp[k]+v[k] for k in range(3));q=normalize(hd.mul(pq,q))
        out.append((p,q))
    return out
def build(base,source,output,drivers=False):
    xml=decode(base.read_bytes());sk=xml.find("Skeleton")
    primary=sk.findall("Joint");names={x.get("name"):i for i,x in enumerate(primary)}
    if len(names)!=71:raise ValueError("Expected stable primary 71-joint indices")
    rows=[(int(x.get("parent_index")),tuple(float(x.get(k)) for k in FIELDS)) for x in primary]
    world=world_pose(rows)
    j=json.loads(source.read_text("utf-8-sig"))["Data"]["RootChunk"]
    src_names=[v["$value"] for v in j["boneNames"]];parents=list(map(int,j["boneParentIndexes"]))
    poses=[trs(v) for v in j["aPoseLS"]]
    if len(src_names)!=len(set(src_names)) or len(src_names)!=len(parents) or len(src_names)!=len(poses):raise ValueError("Invalid source rig")
    if any(p>=i or p< -1 for i,p in enumerate(parents)):raise ValueError("Invalid source hierarchy")
    src_world=world_pose(list(zip(parents,poses)))
    shared_delta=max(math.dist(world[names[name]][0],src_world[i][0]) for i,name in enumerate(src_names) if name in names)
    if shared_delta>.001:raise ValueError("Primary/source bind mismatch")
    anchors=sk.find("Anchors")
    if anchors is not None:sk.remove(anchors)
    extra=[]
    for i,name in enumerate(src_names):
        if name in names:continue
        p=parents[i]
        if p<0 or src_names[p] not in names:raise ValueError("Unresolved source parent "+name)
        parent=names[src_names[p]];pp,pq=world[parent]
        pos,rot=src_world[i]
        local_p=hd.rotate(qinv(pq),tuple(pos[k]-pp[k] for k in range(3)))
        local_q=normalize(hd.mul(qinv(pq),rot))
        values=local_p+local_q+(1.,1.,1.)
        index=len(names);names[name]=index
        attrs={"index":str(index),"tag":str(index),"name":name,"parent_index":str(parent),"parent":src_names[p]}
        attrs.update({k:format(v,".9f") for k,v in zip(FIELDS,values)})
        ET.SubElement(sk,"Joint",attrs);world.append((pos,rot))
        extra.append({"name":name,"index":index,"parent":src_names[p],"source_index":i})
    if drivers:
        # These rules are NorthStar approximations, not recovered RED4
        # procedural animation graphs. All primary indices remain unchanged.
        rules=ET.SubElement(sk,"DeformationDrivers",primary_count="71")
        for item in extra:
            name=item["name"];k=name.lower()
            side="Left" if k.startswith("l_") else "Right" if k.startswith("r_") else ""
            if not side:continue
            a=b=None;weight=.5
            if "_shl_" in k:
                a,b=side+"Arm",side+"ForeArm";weight=.12 if "_0_" in k else .3
            elif "_wrist_" in k:
                a,b=side+"ForeArm",side+"Hand";weight=.35 if "_0_" in k else .7 if "_1_" in k else .95
            elif "_thigh_" in k or "_leg_back_" in k:
                a,b=side+"UpLeg",side+"Leg";weight=.18 if "_0_" in k else .32
            elif "_calf_" in k or "_lowleg_" in k:
                a,b=side+"Leg",side+"Foot";weight=.18
            elif "_knee_" in k:
                a,b=side+"UpLeg",side+"Leg";weight=.55
            elif "_leg_groin_" in k or "_leg_buttock_" in k:
                a,b="Hips",side+"UpLeg";weight=.35
            elif any(v in k for v in ("_deltoid_","_chest_front_","_latissimus","_scapula_")):
                a,b="Spine3",side+"Arm";weight=.45 if "_deltoid_" in k else .25
            elif "_biceps_" in k or "_triceps_" in k:
                a,b=side+"Arm",side+"ForeArm";weight=.2
            elif "_elbow_" in k:
                a,b=side+"Arm",side+"ForeArm";weight=.55
            elif "_butterfly_" in k:
                a,b="Spine3",side+"Shoulder";weight=.5
            if a and b:
                ET.SubElement(rules,"Driver",bone=str(item["index"]),source_a=str(names[a]),source_b=str(names[b]),weight=str(weight))
                item["driver"]={"a":a,"b":b,"weight":weight}
    if anchors is not None:sk.append(anchors)
    if len(names)>256:raise ValueError("Body palette exceeds existing provider ABI")
    logical="characters/humanoid/skeletons/"+output.name
    data=hd.pack_listfile(10,ET.tostring(xml,encoding="utf8",xml_declaration=True),logical,"ymt_skeleton")
    if output.exists() and output.read_bytes()!=data:raise ValueError("Refuse overwrite "+str(output))
    if not output.exists():output.write_bytes(data)
    assert len(decode(data).findall("./Skeleton/Joint"))==len(names)
    return {"source":str(source.relative_to(ROOT.parent)),"source_sha256":sha(source),"primary_sha256":sha(base),"native_sha256":sha(output),"primary_joints":71,"total_joints":len(names),"source_parent_preserved":True,"shared_bind_max_delta_m":shared_delta,"helpers":extra}
def main():
    report={}
    drivers="--drivers" in sys.argv
    suffix="_deformation_driven" if drivers else "_deformation"
    for rig,stem in (("male_base","man_base"),("male_large","man_big"),("female_base","woman_base")):
        sources=list(SOURCE.rglob(stem+"_deformations.rig.json"))
        if len(sources)!=1:raise ValueError("Missing unique source rig "+stem)
        report[rig]=build(RIG/(rig+".ymt"),sources[0],RIG/(rig+suffix+".ymt"),drivers)
        print(rig,report[rig]["total_joints"],"joints",report[rig]["shared_bind_max_delta_m"])
    (RIG/("deformation_drivers.json" if drivers else "deformation_rigs.json")).write_text(json.dumps(report,indent=2)+"\n",encoding="utf8")
if __name__=="__main__":main()
