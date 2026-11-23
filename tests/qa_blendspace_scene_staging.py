"""Inject authored Abby GroundedFoot/IK components into a temporary NSCK QA
scene. Never used to patch a production .nscn file.
"""
from pathlib import Path
import struct,zlib
from blake3 import blake3
from tools.dev.scene_binary import read_nef8_scene_records

def grounded_component(name:str,text:str)->bytes:
    label=name.encode("utf-8")
    data=text.encode("utf-8")
    return struct.pack("<H",len(label))+label+struct.pack("<II",1,len(data))+data

def native_foot_offsets(scene:Path):
    """Get side-specific probe offsets in ankle-local YMT coordinates."""
    from tools.analysis import calibrate_endorphin_foot_contacts as ymt
    ymt.ASSETS=scene.parent/"assets/characters/abby"
    joints={j["name"]:j for j in ymt.load_skeleton()}
    def rotated(q,v):
        x,y,z,w=q
        ux=y*v[2]-z*v[1]; uy=z*v[0]-x*v[2];uz=x*v[1]-y*v[0]
        return (v[0]+2*(w*ux+y*uz-z*uy),
                v[1]+2*(w*uy+z*ux-x*uz),
                v[2]+2*(w*uz+x*uy-y*ux))
    result={}
    for side in ("l","r"):
        ankle=joints[side+"_ankle"]
        heel=joints[side+"_heel"]
        ball=joints[side+"_ball"]
        toe=joints[side+"_toe"]
        toe_delta=rotated(ball["rot"],toe["pos"])
        toe_local=tuple(ball["pos"][i]+toe_delta[i] for i in range(3))
        result[side]=(heel["pos"],toe_local)
    return result

def add_abby_foot_ik_to_temp_scene(path:Path)->None:
    source=path.read_bytes()
    records=read_nef8_scene_records(source)
    start=struct.unpack_from("<Q",source,16)[0]
    original=zlib.decompress(source[start:],-15)
    versions=[struct.unpack_from("<H",original,16+i*28+2)[0]
              for i in range(len(records))]
    records=[(kind,version,eid,payload) for (kind,eid,payload),version
             in zip(records,versions)]
    visuals=[id for kind,version,id,payload in records if kind==7 and
             b"northstar.gameplay.skeletal_mesh" in payload]
    if len(visuals)!=1:
        raise ValueError("Expected exactly one skinned character visual")
    owner=visuals[0]
    offsets=native_foot_offsets(path)
    def foot_record(side):
        heel,toe=offsets[side]
        name="left" if side=="l" else "right"
        values=(*heel,*toe)
        return (name+" "+side+"_ankle "+
                " ".join(f"{value:.7f}" for value in values)+
                " "+side+"_toe")
    for kind,name,contents in [
        (7,"engine.model.ik_chain","left l_upper_leg l_knee l_ankle"),
        (7,"engine.model.ik_chain","right r_upper_leg r_knee r_ankle"),
        (7,"engine.model.grounded_foot",
            foot_record("l")),
        (7,"engine.model.grounded_foot",
            foot_record("r")),
        (7,"engine.model.grounded_body","pelvis -")]:
        records.append((kind,1,owner,grounded_component(name,contents)))
    header=bytearray(128)
    header[:4]=b"NEF8"
    struct.pack_into("<6H",header,4,1,128,6,2,2,0)
    plain=bytearray(b"NSLR"+struct.pack("<HHII",2,0,len(records),28))
    plain.extend(bytes(len(records)*28))
    cursor=len(plain)
    for ordinal,(kind,version,eid,record) in enumerate(records):
        struct.pack_into("<HHQIIII",plain,16+28*ordinal,
            kind,version,eid,cursor,len(record),zlib.crc32(record),ordinal)
        plain.extend(record)
        cursor+=len(record)
    compressor=zlib.compressobj(9,wbits=-15)
    body=compressor.compress(bytes(plain))+compressor.flush()
    table=bytearray(b"NSCK"+struct.pack("<HHII",2,0,1,60))
    offset=128+16+60
    table.extend(struct.pack("<BBHIQII32sI",0,0,0,len(records),
        offset,len(body),len(plain),blake3(plain).digest(),zlib.crc32(body)))
    struct.pack_into("<6Q",header,16,offset,len(body),len(plain),
                     len(records),128,len(table))
    header[64:96]=blake3(plain).digest()
    header[96:112]=blake3(table).digest()[:16]
    struct.pack_into("<Q",header,112,2)
    binary=bytes(header)+bytes(table)+body
    checked=read_nef8_scene_records(binary)
    if len(checked)!=len(records):
        raise ValueError("Staged scene record count validation failed")
    path.write_bytes(binary)
