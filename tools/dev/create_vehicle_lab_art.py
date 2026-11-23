#!/usr/bin/env python3
"""Build locally textured NorthStar vehicle lab art from the user's GTA V install.

DO NOT distribute generated Rockstar textures or converted assets. Original
PNG intermediates remain under out/gta_originals; this uses only selected
materials extracted from the owner's local copy.
"""
from __future__ import annotations
import hashlib, json, math, pathlib, struct, subprocess, sys, zlib
import xml.etree.ElementTree as ET
ROOT=pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from blake3 import blake3
from tools.dev.convert_rustsea_native import native_ydr, verify
from tools.pack_native_ymat import build_ymat
ART=ROOT.parent/"Projects/VehicleSystemsTest/assets"
GTA=ROOT/"out/gta_originals"
MAGICK=pathlib.Path(r"C:\Users\Kayla\Documents\NorthStar\Tools\toolbelt\third_party\imagemagick\bin\magick.cmd")
W=512
def rgba(src: pathlib.Path):
    if not src.is_file():raise FileNotFoundError("Missing extracted GTA V texture: "+str(src))
    if not MAGICK.is_file():raise FileNotFoundError("Missing ImageMagick helper")
    p=subprocess.run(["cmd.exe","/d","/c",str(MAGICK),str(src),
        "-resize",f"{W}x{W}!","-depth","8","rgba:-"],
        stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=45)
    if p.returncode or len(p.stdout)!=W*W*4:
        raise RuntimeError("PNG -> RGBA failed: "+str(src)+":"+p.stderr.decode("utf8","replace")[:200])
    return p.stdout
def nef8(raw:bytes,kind:int,entries:int)->bytes:
    obj=zlib.compressobj(9,wbits=-15)
    packed=obj.compress(raw)+obj.flush()
    header=bytearray(128);header[:4]=b"NEF8"
    struct.pack_into("<6H",header,4,1,128,kind,1,1,0)
    struct.pack_into("<6Q",header,16,128,len(packed),len(raw),entries,0,0)
    header[64:96]=blake3(raw).digest()
    struct.pack_into("<Q",header,112,1)
    return bytes(header)+packed
def build_ytd(sources):
    count=len(sources)
    names=b"".join(k.encode("ascii") for k,_ in sources)
    entries_off=64
    mips_off=entries_off+count*64
    names_off=mips_off+count*32
    idx_bytes=names_off+len(names)
    payload_start=64+idx_bytes
    pixels=[rgba(src) for _,src in sources]
    raw=bytearray(payload_start+sum(map(len,pixels)))
    raw[:4]=b"NETD"
    struct.pack_into("<IIIQQQQ",raw,4,2,64,count,64,idx_bytes,
                     payload_start,sum(map(len,pixels)))
    idx=64;raw[idx:idx+4]=b"NTDX"
    struct.pack_into("<HHIIIIII",raw,idx+4,1,64,32,count,count,
                     entries_off,mips_off,names_off)
    struct.pack_into("<I",raw,idx+32,len(names))
    dataoff=nameoff=0
    for i,((name,_),pixels_i) in enumerate(zip(sources,pixels)):
        e=idx+entries_off+i*64
        color=1 if "normal" in name else 2
        struct.pack_into("<QQQIHHIIIII",raw,e,0,dataoff,len(pixels_i),
                         nameoff,len(name),1,W,W,i,1,color)
        m=idx+mips_off+i*32
        struct.pack_into("<QQIIII",raw,m,dataoff,len(pixels_i),W,W,0,0)
        dataoff+=len(pixels_i);nameoff+=len(name)
    raw[idx+names_off:idx+names_off+len(names)]=names
    raw[payload_start:]=b"".join(pixels)
    return nef8(raw,1,count)

SURF={
    "asphalt":GTA/"cs1roads/im_road_017.png",
    "asphalt_worn":GTA/"cs1roads/cs_rsn_sl_roadb_0008drk.png",
    "asphalt_damage":GTA/"cs1roads/dc_road_damage_dirt_001.png",
    "road_normal":GTA/"cs1roads/im_freeway_road002_n.png",
    "grass":GTA/"grdhwgrassy/im_grass10b.png",
    "pavement":GTA/"id1grounda/im_sidewalk02.png",
    "pavement_normal":GTA/"id1grounda/im_sidewalk02_n.png",
}
def mk_mat(root,name,tex=None,normal=None,rough=0.83,metal=0.,
           tint="1,1,1,1",emissive=False):
    mat=ET.SubElement(root,"Material",name=name,shader="pbr.default")
    ET.SubElement(mat,"Surface",blend="opaque",two_sided="false",alpha_cutoff="0")
    textures=ET.SubElement(mat,"Textures")
    if tex:ET.SubElement(textures,"Texture",slot="base_color",
                         ref="textures/vehicle_lab/gta_surface.ytd@"+tex)
    if normal:ET.SubElement(textures,"Texture",slot="normal",
                         ref="textures/vehicle_lab/gta_surface.ytd@"+normal)
    params=ET.SubElement(mat,"Params")
    for p,t,v in [("base_color","color",tint),("normal_scale","float","1"),
                    ("roughness","float",str(rough)),("metallic","float",str(metal))]:
        ET.SubElement(params,"Param",name=p,type=t,value=v)
    ext=ET.SubElement(mat,"Extensions")
    ET.SubElement(ext,"Property",name="shading_model").text="pbr"
    ET.SubElement(ext,"Property",name="surface_domain").text="surface"

def quad(uvscale=1.,height=0.):
    return [
        (-.5,height,-.5,0,1,0,0,0),
        (-.5,height,.5,0,1,0,0,uvscale),
        (.5,height,.5,0,1,0,uvscale,uvscale),
        (.5,height,-.5,0,1,0,uvscale,0)
    ],[0,1,2,0,2,3]

def terrain():
    # One contiguous 850m square with a flat drivable corridor;
    # outside the course, smooth authored hills create a real horizon.
    N=47;verts=[];tris=[];spread=850.
    for row in range(N):
        z=(row/(N-1)-.5)*spread
        for col in range(N):
            x=(col/(N-1)-.5)*spread
            d=max(0.,abs(x)-25.)
            slope=min(1.,d/95.)
            # Near the physics drivable area there is no fake elevation.
            h=-.17+ slope*slope*(4.6*math.sin(x*.016+z*.018)+
                  6.0*math.sin(z*.011-x*.009)+6.5)
            verts.append((x,h,z,0,1,0,
                         col/(N-1)*85,row/(N-1)*85))
    for row in range(N-1):
        for col in range(N-1):
            a=row*N+col;b=a+1;c=a+N;d=c+1
            tris.extend((a,c,d,a,d,b))
    return verts,tris

def cuboid(x0,y0,z0,x1,y1,z1):
    verts=[];inds=[]
    faces=[
        ([(x0,y0,z1),(x1,y0,z1),(x1,y1,z1),(x0,y1,z1)],(0,0,1)),
        ([(x1,y0,z0),(x0,y0,z0),(x0,y1,z0),(x1,y1,z0)],(0,0,-1)),
        ([(x0,y0,z0),(x0,y0,z1),(x0,y1,z1),(x0,y1,z0)],(-1,0,0)),
        ([(x1,y0,z1),(x1,y0,z0),(x1,y1,z0),(x1,y1,z1)],(1,0,0)),
        ([(x0,y1,z1),(x1,y1,z1),(x1,y1,z0),(x0,y1,z0)],(0,1,0)),
        ([(x0,y0,z0),(x1,y0,z0),(x1,y0,z1),(x0,y0,z1)],(0,-1,0))]
    for p,n in faces:
        base=len(verts)
        for pt,uv in zip(p,[(0,0),(1,0),(1,1),(0,1)]):
            verts.append((*pt,*n,*uv))
        inds.extend([base,base+1,base+2,base,base+2,base+3])
    return verts,inds

def cylinder(radius,height,sides=18,axis="y"):
    vs=[];ix=[]
    for h in [0.,height]:
        for i in range(sides):
            ang=2*math.pi*i/sides
            a,b=math.cos(ang),math.sin(ang)
            if axis=="y":pt=(a*radius,h,b*radius);nor=(a,0,b)
            else:pt=(a*radius,b*radius,h);nor=(a,b,0)
            vs.append((*pt,*nor,i/sides,h/max(height,.01)))
    for i in range(sides):
        j=(i+1)%sides
        ix.extend((i,j,sides+j,i,sides+j,sides+i))
    return vs,ix

def strict_native_ydr(name, ref, vertices, indices):
    # Older rustsea native_ydr() omitted drawable record metadata that the
    # current NorthStar parser validates. Populate ABI5 single-drawable
    # record: part_count @ record+16, payload ptr @ record+64 and size @ +72.
    original=native_ydr(name,"main",ref,vertices,indices)
    uncompressed=zlib.decompress(original[128:],-15)
    body=bytearray(uncompressed)
    if struct.unpack_from("<III",body,0)!=(5,1,40):
        raise RuntimeError("Unexpected native YDR header")
    geometry=struct.unpack_from("<Q",body,32)[0]
    if geometry>=len(body) or len(body)-geometry<124:
        raise RuntimeError("Broken native YDR geometry")
    struct.pack_into("<I",body,56,1) # drawable record+16
    struct.pack_into("<QQ",body,104,geometry,len(body)-geometry)
    if struct.unpack_from("<Q",body,104)[0]!=geometry:
        raise RuntimeError("Native YDR record patch failed")
    return nef8(bytes(body),2,1)

def write_art():
    out=ART/"models/vehicle_lab";out.mkdir(parents=True,exist_ok=True)
    # The actual Rockstar YFT meshes now replace these obsolete QA stand-ins.
    for obsolete in ("signal_pole","signal_arm","signal_head",
                     "signal_red","signal_yellow","signal_green"):
        (out/(obsolete+".ydr")).unlink(missing_ok=True)
    sources=list(SURF.items())
    ytd=ART/"textures/vehicle_lab/gta_surface.ytd"
    ytd.parent.mkdir(parents=True,exist_ok=True)
    ytd.write_bytes(build_ytd(sources))
    matroot=ET.Element("YmatMaterialLibrary",version="2",
                        schema="northstarcpp.ymat.material_library.v2")
    for name,tex,normal,rough,metal,tint in [
        ("asphalt","asphalt","road_normal",.91,0.,"1,1,1,1"),
        ("asphalt_worn","asphalt_worn","road_normal",.95,0.,"1,1,1,1"),
        ("grass","grass",None,.94,0.,"1,1,1,1"),
        ("pavement","pavement","pavement_normal",.88,0.,"1,1,1,1"),
        ("paint_white",None,None,.83,0.,".91,.91,.87,1"),
        ("paint_yellow",None,None,.83,0.,".97,.67,.11,1"),
    ]:mk_mat(matroot,name,tex,normal,rough,metal,tint)
    ET.indent(matroot,space="  ")
    xml=b'<?xml version="1.0" encoding="utf-8"?>\n'+ET.tostring(matroot,encoding="utf-8")+b"\n"
    mpath=ART/"materials/vehicle_lab.ymat"
    mpath.parent.mkdir(parents=True,exist_ok=True)
    (mpath.with_suffix(".ymat.xml")).write_bytes(xml)
    mpath.write_bytes(build_ymat(xml))
    objects={
      "asphalt_tile":("asphalt",*quad(1.0)),
      "cracked_asphalt_tile":("asphalt_worn",*quad(1.0)),
      "grass_hills":("grass",*terrain()),
      "pavement_tile":("pavement",*quad(1.0)),
      "yellow_marking":("paint_yellow",*quad(1.0)),
      "white_marking":("paint_white",*quad(1.0)),
    }
    manifest={"source":"local GTA V install, original PNG intermediates not included",
         "texture_sources":{},"models":{}}
    for name,source in sources:manifest["texture_sources"][name]={
        "relative_source":str(source.relative_to(GTA)).replace("\\","/"),
        "sha256":hashlib.sha256(source.read_bytes()).hexdigest()}
    for name,(material,v,i) in objects.items():
        ref="materials/vehicle_lab.ymat@"+material
        file=out/(name+".ydr")
        file.write_bytes(strict_native_ydr(name,ref,v,i))
        manifest["models"][name]=verify(file,ref)
    p=ART/"vehicle_lab_art_manifest.json"
    p.write_text(json.dumps(manifest,indent=2)+"\n",encoding="utf8")
    print(json.dumps({"ok":True,"texture_count":len(sources),
      "model_count":len(objects),"triangles":sum(x["triangles"] for x in manifest["models"].values()),
      "ytd_bytes":ytd.stat().st_size},indent=2))

if __name__=="__main__":write_art()
