#!/usr/bin/env python3
"""Cook source Unreal Landscape and solid static YDR geometry to native Jolt colliders."""
import gzip,hashlib,json,math,struct,zlib,sys
from pathlib import Path
from blake3 import blake3
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.dev.convert_rustsea_native import pack_nef8
from tools.dev.cp77_glb_parts_to_ydr import verify_parts
P=ROOT.parent/"Projects"/"ActionRPG_NorthStar"
A=P/"assets"
M=P/"migration"
LAND="models/unreal/Environment/Landscape_ActionRPG_P.ydr"
MATERIAL="materials/unreal_sources/Environment/Materials/Rocks/MI_Cave_Rock_Flat.ymat@MI_Cave_Rock_Flat"
SOLID=("SM_Cave_Rock","SM_Cave_StoneCluster","SM_Cave_Brick",
       "SM_Cave_Wood_Beam","SM_Cave_Tree","SM_Aspen_Tree","SM_Ice_Fort_Brazier")
def put(path,blob):
    path.parent.mkdir(parents=True,exist_ok=True)
    if path.exists():
        if path.read_bytes()!=blob:raise FileExistsError("Existing cooked asset differs: "+str(path))
    else:path.write_bytes(blob)
def mesh(path):
    packed=path.read_bytes()
    if packed[:4]!=b"NEF8":raise ValueError("Not YDR")
    b=zlib.decompress(packed[128:],-15)
    if blake3(b).digest()!=packed[64:96] or struct.unpack_from("<III",b,0)!=(5,1,40):
        raise ValueError("YDR checksum/layout mismatch")
    geo=struct.unpack_from("<Q",b,32)[0]
    parts=struct.unpack_from("<I",b,geo)[0]
    at=geo+72;vertices=[];indices=[]
    for _ in range(parts):
        _,_,nv,ni=struct.unpack_from("<4I",b,at)
        skin,stride=struct.unpack_from("<II",b,at+40)
        if not 0<nv<=18000 or ni%3 or skin!=1 or stride!=48:
            raise ValueError("Unsupported source triangle topology")
        at+=52;start=len(vertices)
        vertices.extend(struct.unpack_from("<3f",b,at+i*80) for i in range(nv))
        at+=80*nv
        for i in range(ni):
            v=struct.unpack_from("<I",b,at+4*i)[0]
            if v>=nv:raise ValueError("Invalid triangle")
            indices.append(start+v)
        at+=4*ni
    if at!=len(b):raise ValueError("Trailing source YDR bytes")
    return vertices,indices
def ncm(asset,vertices,indices):
    ref=asset.encode("utf8")
    if not vertices or not indices or len(ref)>256 or len(vertices)>18000 or len(indices)>54000:
        raise ValueError("Exceeds native collider limits")
    b=bytearray(struct.pack("<4sIII",b"NCM1",len(ref),len(vertices),len(indices)))
    b.extend(ref)
    for xyz in vertices:
        if not all(math.isfinite(x) and abs(x)<100000 for x in xyz):
            raise ValueError("Nonfinite collider vertex")
        b.extend(struct.pack("<3f",*xyz))
    for i in indices:
        if not 0<=i<len(vertices):raise ValueError("Invalid collider index")
        b.extend(struct.pack("<I",i))
    if len(b)>900000:raise ValueError("Native collider >900KB")
    return bytes(b)
def landscape():
    f=M/"exports"/"landscape"/"ActionRPG_P_Landscape_Collision_v2.json.gz"
    src=json.loads(gzip.decompress(f.read_bytes()))
    if src.get("missing_samples") or src.get("original_grid_quads")!=63:
        raise ValueError("Source Unreal Landscape not fully sampled")
    v=[(p[0]/100.,p[2]/100.,-p[1]/100.) for p in src["vertices_world_cm"]]
    i=[k for tri in src["triangles"] for k in tri]
    if len(v)!=4096 or len(i)!=23814:raise ValueError("Landscape grid changed")
    return v,i
def landscape_ydr(v,i):
    if not(A/MATERIAL.split("@")[0]).is_file():raise FileNotFoundError("Terrain YMAT absent")
    normals=[[0.,0.,0.]for _ in v]
    for at in range(0,len(i),3):
        a,b,c=[v[n]for n in i[at:at+3]]
        ab=[b[k]-a[k]for k in range(3)]
        ac=[c[k]-a[k]for k in range(3)]
        n=(ab[1]*ac[2]-ab[2]*ac[1],
           ab[2]*ac[0]-ab[0]*ac[2],
           ab[0]*ac[1]-ab[1]*ac[0])
        for j in i[at:at+3]:
            for k in range(3):normals[j][k]+=n[k]
    vert=[]
    for j,(xyz,n) in enumerate(zip(v,normals)):
        length=math.sqrt(sum(x*x for x in n))
        if length<1e-7 or n[1]<=0:raise ValueError("Landscape winding invalid")
        vert.append((*xyz,*(x/length for x in n),(j%64)/8.,(j//64)/8.))
    names=b"Original_Landscape\0Terrain\0"+MATERIAL.encode("ascii")+b"\0"
    header=bytearray(120)
    offset=120+len(names)
    struct.pack_into("<III",header,0,5,1,40)
    struct.pack_into("<QQQ",header,16,120,len(names),offset)
    # Drawable ABI5 record begins at offset 40: name at +8 (48),
    # actual part_count is at +16 (56), NOT +12.
    struct.pack_into("<I",header,48,0)
    struct.pack_into("<I",header,56,1)
    for k in range(3):
        struct.pack_into("<f",header,76+4*k,min(x[k]for x in v))
        struct.pack_into("<f",header,88+4*k,max(x[k]for x in v))
    geo=bytearray(72)
    struct.pack_into("<II",geo,0,1,1)
    desc=bytearray(52)
    struct.pack_into("<4I",desc,0,len(b"Original_Landscape\0"),
                     len(b"Original_Landscape\0Terrain\0"),len(vert),len(i))
    struct.pack_into("<II",desc,40,1,48)
    geo.extend(desc)
    for x in vert:geo.extend(struct.pack("<8f",*x))
    geo.extend(bytes(48*len(vert)))
    geo.extend(struct.pack("<"+str(len(i))+"I",*i))
    struct.pack_into("<QQ",header,104,offset,len(geo))
    return pack_nef8(bytes(header)+names+bytes(geo),2,1)
def cook():
    v,i=landscape()
    binary=landscape_ydr(v,i)
    dst=A/LAND
    if dst.is_file() and dst.read_bytes()!=binary:
        # Match the exact previous *generated* YDR from this cooking tool:
        # incorrect part_count offset 52 instead of native ABI offset 56.
        old_head=zlib.decompress(binary[128:],-15)
        old=bytearray(old_head)
        struct.pack_into("<II",old,48,0,1)
        struct.pack_into("<I",old,56,0)
        old_binary=pack_nef8(bytes(old),2,1)
        if dst.read_bytes()!=old_binary:
            raise FileExistsError("Refusing to replace an edited Landscape YDR")
        bak=dst.with_suffix(".ydr.before_table_offset_fix.bak")
        if bak.exists() and bak.read_bytes()!=old_binary:
            raise FileExistsError("Original terrain YDR backup differs")
        if not bak.exists():bak.write_bytes(old_binary)
        dst.write_bytes(binary)
    else:put(dst,binary)
    verify_parts(dst,[MATERIAL])
    entries={}
    for f in sorted((A/"models"/"unreal").rglob("*.ydr")):
        if f==dst or not f.stem.startswith(SOLID):continue
        asset=f.relative_to(A).as_posix()
        xyz,ind=mesh(f)
        blob=ncm(asset,xyz,ind)
        name=(A/"collision"/"unreal"/f.relative_to(A/"models"/"unreal")).with_suffix(".ncm")
        put(name,blob)
        entries[asset]={"collision_file":name.relative_to(A).as_posix(),
                       "vertices":len(xyz),"triangles":len(ind)//3,
                       "sha256":hashlib.sha256(blob).hexdigest()}
    lb=ncm(LAND,v,i)
    lf=A/"collision"/"unreal"/"Environment"/"Landscape_ActionRPG_P.ncm"
    put(lf,lb)
    entries[LAND]={"collision_file":lf.relative_to(A).as_posix(),
                   "vertices":len(v),"triangles":len(i)//3,
                   "sha256":hashlib.sha256(lb).hexdigest()}
    report={"schema":"northstar.actionrpg.collision_cook.v1",
            "landscape_asset":LAND,"landscape_vertices":len(v),
            "landscape_triangles":len(i)//3,
            "landscape_source":"Original Unreal Chaos heightfield collision",
            "source_collider_shapes":entries,
            "original_unreal_multilayer_material_parity":False,
            "triangular_collision_geometry_verified":True}
    out=M/"native_collision_cook_report.json"
    out.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    return {"landscape_triangles":len(i)//3,"unique_colliders":len(entries)}
if __name__=="__main__":
    print(json.dumps(cook(),indent=2))
