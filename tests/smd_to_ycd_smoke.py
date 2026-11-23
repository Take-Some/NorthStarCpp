"""SMD-to-YCD compiler smoke test; synthetic test input only."""
from pathlib import Path
import importlib.util
import struct
import sys
import tempfile
import zlib
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
sys.path.insert(0,str(ROOT/"tools"))
from native_decoded_tracks_to_ycd import skeleton_names
spec=importlib.util.spec_from_file_location("smd_importer",
    ROOT/"tools/dev/import_smd_character_ycd.py")
m=importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
ymt=ROOT/"engine/northstarcpp/resources/sharedAssets/characters/ellie/models/ellie.ymt"
joints=skeleton_names(ymt)
assert "root" in joints and "pelvis" in joints
with tempfile.TemporaryDirectory() as temp:
    p=Path(temp)/"test.smd"
    p.write_text("""version 1
nodes
0 "root" -1
1 "pelvis" 0
end
skeleton
time 0
0 0 0 0 0 0 0
1 0 0 0 0 0 0
time 1
0 0.1 0 0 0 0 0
1 0 0 0.2 0 0 0.1
end
""",encoding="utf8")
    blob,info=m.build(p,"ellie","qa_smd",30.0,False)
    assert blob[:4]==b"NEF8"
    compressed,uncompressed=struct.unpack_from("<QQ",blob,16)
    raw=zlib.decompress(blob[-compressed:],-15)
    assert uncompressed==len(raw)
    assert struct.unpack_from("<II",raw,48+16)==(2,2)
    start,length=struct.unpack_from("<QQ",raw,48+40)
    assert length==2*(4+40*2)
    ids=struct.unpack_from("<2I",raw,start)
    assert ids==(joints.index("root"),joints.index("pelvis"))
    assert info["joint_tracks"]==2
    p.write_text(p.read_text("utf8").replace("pelvis","unknown_native_bone"),encoding="utf8")
    try:m.build(p,"ellie","qa_smd",30.0,False)
    except m.SmdError:pass
    else:raise AssertionError("Wrong YMT joint accepted")
print("PASS SMD->YCD exact bone mapping and binary roundtrip")
