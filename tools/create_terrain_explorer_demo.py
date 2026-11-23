#!/usr/bin/env python3
"""Author and verify a standalone playable NorthStar landscape demonstration.

Run: python tools/create_terrain_explorer_demo.py
     python tools/create_terrain_explorer_demo.py --verify

Creates one NEF8 Scene V3, a native YDR textured plaza, a native YTD texture
dictionary, XML-first YMAT assets, and an editable .nterrain.xml. Never
overwrites an existing demo.
"""
from __future__ import annotations

import argparse
import json
import math
import random
import shutil
import struct
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from tools.create_abby_pistol_demo import entity
from tools.dev.scene_binary import _text, pack_listfile, read_nef8_scene_records, validate_nef8_scene
from tools.dev.create_vehicle_lab_art import strict_native_ydr, nef8, cuboid
from tools.dev.convert_rustsea_native import verify as verify_native_ydr
from tools.pack_native_ymat import build_ymat

SOURCE = ROOT.parent / "Projects" / "AbbyPistolDemo"
DEST = ROOT.parent / "Projects" / "TerrainExplorerDemo"
SEED = 64103
GRID_QUADS = 32
CHUNK_WIDTH = 32
TERRAIN_SIZE = 6
TEXTURE_SIZE = 256

def label(payload: bytes) -> str:
    length = struct.unpack_from("<H", payload)[0]
    return payload[2:2 + length].decode("utf-8")

def source_player_records():
    source = read_nef8_scene_records((SOURCE / "main.nscn").read_bytes())
    wanted = {
        "Demo Pawn", "PlayerController", "CharacterMotor", "Camera",
        "SkeletalMesh", "DirectionalLight", "SkyLight",
    }
    ids = {uid for kind, uid, payload in source if kind == 2 and label(payload) in wanted}
    found = {label(payload) for kind, uid, payload in source if kind == 2 and uid in ids}
    if found != wanted:
        raise RuntimeError("Expected playable Abby Pawn components and lights: " + repr(wanted - found))
    return [(kind, uid, payload) for kind, uid, payload in source
            if (kind == 2 or kind == 7) and uid in ids], ids

def add_component(uid: int, kind: str, payload: str):
    data = payload.encode("utf-8")
    return (7, uid, _text(kind) + struct.pack("<II", 1, len(data)) + data)

def landscape_component(uid: int):
    xml = (
        '<Landscape version="1" asset="assets/streaming/greenfield.nterrain.xml" '
        'material="materials/terrain_surface.ymat@grass" componentsX="6" componentsZ="6">'
        '<Settings seed="64103" width="32" renderQuads="32" collisionQuads="16" '
        'radius="3" maxLod="3" baseHeight="-2.6" verticalScale="12" skirtDepth="2"/>'
        '</Landscape>'
    )
    return add_component(uid, "engine.world.landscape", xml)

def scene_bytes():
    from_base, used = source_player_records()
    records = [(1, 0, _text("Terrain Explorer Demo") +
                struct.pack("<fffII", 260.0, 420.0, 1.0, 96, 96))]
    records.extend(from_base)
    uid = max(used) + 1
    def add(name, x, y, z, size, color, *, asset="", visible=True,
            collision=True, mass=0.0):
        nonlocal uid
        current = uid
        uid += 1
        records.append(entity(name, current, x, y, z, size, color, mass,
                              asset=asset, visible=visible, collision=collision))
        return current
    landscape_id = add("Landscape Greenfield", 0, 0, 0, .05, 0x56895B,
                       collision=False)
    records.append(landscape_component(landscape_id))
    add("Textured Concrete Plaza", 0, 0, 0, 1, 0xA3A3A2,
        asset="models/concrete_plaza.ydr", collision=False)
    # Bottom-anchored cuboid in scene physics. Its top is just below the
    # visible concrete slab surface (0.08m). It does not duplicate terrain.
    add("Plaza Static Collider", 0, -26.02, 0, 26.1, 0x6D7574,
        visible=False, collision=True)
    for index, (x, z) in enumerate((( -15, -15), (15, -15),
                                    (-15, 15), (15, 15)), 1):
        add("Plaza Corner Marker %02d" % index, x, -.25, z,
            .7, 0xE9BA65)
    raw = pack_listfile(records, record_versions={2: 2})
    if validate_nef8_scene(raw) != len(records):
        raise RuntimeError("NEF8 Scene records failed validation")
    return raw

def u32(value):
    return value & 0xffffffff

def hash2(seed, ix, iz):
    h = u32(seed ^ u32(ix * 0x9e3779b1) ^ u32(iz * 0x85ebca6b))
    h = u32((h ^ (h >> 16)) * 0x7feb352d)
    h = u32((h ^ (h >> 15)) * 0x846ca68b)
    return u32(h ^ (h >> 16))

def smooth(t):
    return t*t*(3-2*t)

def value_noise(seed, x, z, scale):
    px, pz = x/scale, z/scale
    ix, iz = math.floor(px), math.floor(pz)
    tx, tz = smooth(px-ix), smooth(pz-iz)
    def at(dx, dz):
        return hash2(seed, ix+dx, iz+dz) / 0xffffffff
    a = at(0, 0)*(1-tx) + at(1, 0)*tx
    b = at(0, 1)*(1-tx) + at(1, 1)*tx
    return a*(1-tz) + b*tz

def base_height(x,z):
    broad=value_noise(SEED,x,z,336)
    medium=value_noise(SEED^0xa78be429,x,z,112)
    detail=value_noise(SEED^0x41c64e6d,x,z,37)
    return -2.6 + 12*(.58*(broad-.5) + .29*(medium-.5) + .13*(detail-.5))

def terrain_xml():
    root=ET.Element("NorthStarTerrain",version="1")
    ET.SubElement(root,"Settings",seed=str(SEED),quads=str(GRID_QUADS),
                  width=str(CHUNK_WIDTH),revision="1")
    materials=ET.SubElement(root,"Materials")
    for i, name in enumerate(("grass","rock","soil","concrete")):
        ET.SubElement(materials,"Material",index=str(i),
                      reference="materials/terrain_surface.ymat@"+name)
    species=ET.SubElement(root,"FoliageSpecies")
    for i in range(4):
        ET.SubElement(species,"Species",index=str(i),prefab="")
    heights=ET.SubElement(root,"Heights")
    splat=ET.SubElement(root,"Splat")
    for z in range(-52,53):
        for x in range(-35,36):
            r=max(abs(x),abs(z))
            if r <= 13:
                alpha=1
            elif r < 26:
                alpha=1-smooth((r-13)/13)
            else:
                alpha=0
            if alpha:
                # Terrain is lowered underneath the plaza, otherwise terrain
                # interpolation and the static plaza could z-fight.
                delta=(-.48-base_height(x,z))*alpha
                if abs(delta)>1e-7:
                    ET.SubElement(heights,"Sample",x=str(x),z=str(z),
                                  delta=format(delta,".8f"))
            # Four layers: grass = default, rock = ridges, soil = path
            # around the plaza, concrete = southern access path.
            path = z < -13 and z > -49 and abs(x) < 3.5
            ring = 13 < r < 23
            rock = .84 if ((abs(x)>27 or abs(z)>36) and
                math.sin(x*.17+z*.07)>-.15 and not path) else .0
            soil = .72 if ring else (.12 if r<14 else .0)
            concrete = .88 if path else 0.
            grass = max(.0, 1-rock-soil-concrete)
            values=[grass,rock,soil,concrete]
            total=sum(values)
            if not total:
                values=[1.,0.,0.,0.];total=1.
            values=[v/total for v in values]
            if values[0] < .99999:
                ET.SubElement(splat,"Sample",x=str(x),z=str(z),
                              **{"w"+str(i):format(w,".6f") for i,w in enumerate(values)})
    ET.SubElement(root,"Foliage")
    ET.indent(root,space="  ")
    return b'<?xml version="1.0" encoding="utf-8"?>\n'+ET.tostring(root,encoding="utf-8")+b"\n"

def texture(name):
    size=TEXTURE_SIZE
    rng=random.Random({"grass":100,"rock":101,"soil":102,"concrete":103}[name])
    colors={
        "grass":(73,111,57),
        "rock":(113,119,114),
        "soil":(119,87,57),
        "concrete":(156,155,145),
    }
    base=colors[name]
    out=bytearray(size*size*4)
    for y in range(size):
        for x in range(size):
            noise=rng.randrange(-24,25)
            ripple=7*math.sin(x*.13+y*.09)+4*math.sin(x*.49-y*.31)
            seam=0
            if name=="concrete":
                if (x%64 in (0,1)) or (y%64 in (0,1)):
                    seam=-39
                ripple*=.16
                noise*=.55
            if name=="rock":ripple*=1.6
            if name=="grass":ripple*=.7
            if name=="soil":ripple*=.45
            i=4*(y*size+x)
            for c in range(3):
                out[i+c]=max(0,min(255,int(base[c]+noise+ripple+seam)))
            out[i+3]=255
    return bytes(out)

def texture_ytd():
    sources=[(n,texture(n)) for n in ("grass","rock","soil","concrete")]
    count=len(sources);size=TEXTURE_SIZE
    names=b"".join(n.encode("ascii") for n,_ in sources)
    entries_off=64
    mips_off=entries_off+count*64
    names_off=mips_off+count*32
    idx_bytes=names_off+len(names)
    payload_start=64+idx_bytes
    raw=bytearray(payload_start+sum(len(pixels) for _,pixels in sources))
    raw[:4]=b"NETD"
    struct.pack_into("<IIIQQQQ",raw,4,2,64,count,64,idx_bytes,
                     payload_start,sum(len(pixels) for _,pixels in sources))
    idx=64;raw[idx:idx+4]=b"NTDX"
    struct.pack_into("<HHIIIIII",raw,idx+4,1,64,32,count,count,
                     entries_off,mips_off,names_off)
    struct.pack_into("<I",raw,idx+32,len(names))
    data_off=name_off=0
    for i,(name,pixels) in enumerate(sources):
        e=idx+entries_off+i*64
        struct.pack_into("<QQQIHHIIIII",raw,e,0,data_off,len(pixels),
                         name_off,len(name),1,size,size,i,1,2)
        m=idx+mips_off+i*32
        struct.pack_into("<QQIIII",raw,m,data_off,len(pixels),size,size,0,0)
        data_off+=len(pixels)
        name_off+=len(name)
    raw[idx+names_off:idx+names_off+len(names)]=names
    raw[payload_start:]=b"".join(pixels for _,pixels in sources)
    return nef8(bytes(raw),1,count)

def material_xml():
    root=ET.Element("YmatMaterialLibrary",version="2",
                    schema="northstarcpp.ymat.material_library.v2")
    for name in ("grass","rock","soil","concrete"):
        mat=ET.SubElement(root,"Material",name=name,shader="pbr.default")
        ET.SubElement(mat,"Surface",blend="opaque",two_sided="false",alpha_cutoff="0")
        textures=ET.SubElement(mat,"Textures")
        ET.SubElement(textures,"Texture",slot="base_color",
                      ref="textures/terrain_surface.ytd@"+name)
        params=ET.SubElement(mat,"Params")
        for key, kind, value in (
                ("base_color","color","1,1,1,1"),
                ("roughness","float",".91" if name!="concrete" else ".83"),
                ("metallic","float","0")):
            ET.SubElement(params,"Param",name=key,type=kind,value=value)
        ext=ET.SubElement(mat,"Extensions")
        ET.SubElement(ext,"Property",name="shading_model").text="pbr"
        ET.SubElement(ext,"Property",name="surface_domain").text="surface"
    ET.indent(root,space="  ")
    return b'<?xml version="1.0" encoding="utf-8"?>\n'+ET.tostring(root,encoding="utf-8")+b"\n"

def plaza_mesh():
    vertices,indices=cuboid(-13,-.4,-13,13,.08,13)
    # Texture-repeat across the physical 26m square rather than stretching
    # a 256px texture over the entire concrete surface.
    vertices=[(x,y,z,nx,ny,nz,u*10,v*10)
              for x,y,z,nx,ny,nz,u,v in vertices]
    ref="materials/terrain_surface.ymat@concrete"
    return strict_native_ydr("concrete_plaza",ref,vertices,indices)

MAIN_SCRIPT = '''// NorthStar Terrain Explorer - engine services, not bespoke renderer/physics.
import { API, Factory, PlayerCharacterVisual, Logger } from "@northstar/engine";
API.render.sky.configure({
  enabled: true, timeOfDay: 14.0, dayLengthSeconds: 2400,
  latitudeDegrees: 48, dayOfYear: 175,
  cloudCoverage: .33, cloudSpeed: .016,
  sun: true, moon: true, stars: true, clouds: true
});
Factory.script(PlayerCharacterVisual);
Logger.info("[TerrainExplorerDemo] Greenfield / native Landscape / Abby Pawn");
'''
README = '''# Terrain Explorer Demo

Playable NorthStarCpp Scene V3 demo authored to exercise finite Landscape,
terrain edit XML, splat layers, textured concrete geometry and Abby Pawn.

Open **Projects/TerrainExplorerDemo/main.nscn** in Qt Editor or run run.cmd.

Objects: Landscape Greenfield (one engine.world.landscape component),
Textured Concrete Plaza (native NEF8 YDR, concrete PBR UVs),
Plaza Static Collider (native static physics), demo Abby Pawn with
CharacterMotor/CameraRig/PlayerController/SkeletalMesh, sunlight and skylight.

Landscape: 6 x 6 chunks, 32 m each = 192 m x 192 m; seed 64103;
32 render quads per chunk, 16 collision quads, max LOD 3.
Editable heights and splat weights are in assets/streaming/greenfield.nterrain.xml.
Grass, rock, soil, concrete are 4 independent material slots in
assets/materials/terrain_surface.ymat.xml, compiled as terrain_surface.ymat,
sampling the native textures/terrain_surface.ytd dictionary.
The plaza is 26 m x 26 m, top +0.08 m, with a single hidden static collider.
The spawn at (0,0.7,-8) is on the plaza, not under the terrain.

WASD + mouse to move/look, Space to jump, Escape to exit Play-in-Editor.
Physics is Jolt; renderer preference is Vulkan. Player and sky reuse shared
engine assets and API. Do not add another physics world or AssetStore.

Validation:
  python tools/create_terrain_explorer_demo.py --verify

Notes: all four painted layers are submitted as separately textured YMAT
material batches. Current GPU path selects a stable weighted triangle layer;
true per-pixel continuous splat blending remains a future renderer upgrade.
On-device visual acceptance still requires a screenshot review.
'''
def manifest():
    return {
        "schema_version":"1","engine":"NorthStarCpp",
        "name":"Terrain Explorer Demo","game_mode":"explore",
        "category":"Games","template":"sandbox",
        "description":"Abby Pawn, textured concrete plaza and editable native greenfield landscape",
        "tags":["Terrain","Landscape","Character","PBR","Jolt","Vulkan"],
        "startup_scene":"main.nscn","asset_root":"assets",
        "state":"playable-development","genre":"terrain-exploration",
        "level":"Greenfield Landscape",
        "scripting":{"runtime":"V8","entry":"scripts/main.js"},
        "providers":{"engine.physics":"jolt","engine.render":"vulkan"},
        "sky":{"mode":"hybrid","sun":"true","clouds":"true",
               "timeOfDay":"14.0"}
    }

def files():
    src_main=SOURCE / "assets/scripts/playerConfig.js"
    if not src_main.is_file():
        raise FileNotFoundError("Player configuration missing: "+str(src_main))
    xml=material_xml()
    return {
        "main.nscn":scene_bytes(),
        "northstarcpp.project.json":json.dumps(manifest(),indent=2,ensure_ascii=False)+"\n",
        "assets/scripts/main.js":MAIN_SCRIPT,
        "assets/scripts/playerConfig.js":src_main.read_bytes(),
        "assets/materials/terrain_surface.ymat.xml":xml,
        "assets/materials/terrain_surface.ymat":build_ymat(xml),
        "assets/textures/terrain_surface.ytd":texture_ytd(),
        "assets/models/concrete_plaza.ydr":plaza_mesh(),
        "assets/streaming/greenfield.nterrain.xml":terrain_xml(),
        "README.md":README,
        "run.cmd":(SOURCE/"run.cmd").read_text("utf-8"),
    }

def verify():
    scene=DEST/"main.nscn"
    if not scene.exists():
        raise FileNotFoundError(scene)
    count=validate_nef8_scene(scene.read_bytes())
    records=read_nef8_scene_records(scene.read_bytes())
    names={label(value) for kind,uid,value in records if kind==2}
    components={label(value) for kind,uid,value in records if kind==7}
    expected={"Demo Pawn","CharacterMotor","Camera","SkeletalMesh",
              "PlayerController","Landscape Greenfield",
              "Textured Concrete Plaza","Plaza Static Collider"}
    assert expected <= names, expected-names
    assert "engine.world.landscape" in components
    terrain=ET.parse(DEST/"assets/streaming/greenfield.nterrain.xml").getroot()
    assert terrain.tag=="NorthStarTerrain"
    assert len(terrain.find("Materials"))==4
    assert len(terrain.find("Heights"))>100
    splat = terrain.find("Splat")
    assert len(splat)>100
    coverage = [0, 0, 0, 0]
    for sample in splat:
        weights = [float(sample.get("w"+str(i))) for i in range(4)]
        coverage[max(range(4), key=lambda i: weights[i])] += 1
    assert all(value>0 for value in coverage), coverage
    mat=ET.parse(DEST/"assets/materials/terrain_surface.ymat.xml").getroot()
    assert len(mat.findall("Material"))==4
    native=verify_native_ydr(DEST/"assets/models/concrete_plaza.ydr",
                              "materials/terrain_surface.ymat@concrete")
    assert (DEST/"assets/textures/terrain_surface.ytd").stat().st_size>100_000
    print(json.dumps({"ok":True,"project":str(DEST),"scene_records":count,
        "landscape_chunks":36,"height_samples":len(terrain.find("Heights")),
        "splat_samples":len(terrain.find("Splat")),"plaza_mesh":native},indent=2))
    return 0

def create():
    if DEST.exists():
        raise RuntimeError("Refusing to overwrite existing project: "+str(DEST))
    bundle=files()
    for relative,data in bundle.items():
        path=DEST/relative
        path.parent.mkdir(parents=True,exist_ok=True)
        if isinstance(data,bytes):
            path.write_bytes(data)
        else:
            path.write_text(data,encoding="utf-8")
    return verify()

if __name__=="__main__":
    ap=argparse.ArgumentParser()
    ap.add_argument("--verify",action="store_true")
    args=ap.parse_args()
    sys.exit(verify() if args.verify else create())
