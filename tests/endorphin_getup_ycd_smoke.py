"""Verify four original NorthStar Abby get-up YCD clips and deterministic bake."""
from pathlib import Path
import json,struct,sys,zlib
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.dev.author_endorphin_getup import Rig,ROLES,FRAMES,OUT,pack_original
from blake3 import blake3

def run():
    rig=Rig("abby")
    assert FRAMES==73
    for role in ROLES:
        file=OUT/(role+".ycd")
        raw=file.read_bytes()
        zipped,plain=struct.unpack_from("<QQ",raw,16)
        assert raw[:4]==b"NEF8" and zipped>0
        decoded=zlib.decompress(raw[-zipped:],-15)
        assert len(decoded)==plain and blake3(decoded).digest()==raw[32:64]
        meta=json.loads(raw[64:-zipped])
        assert meta["source_game_animation"] is False
        assert meta["source_format"]=="northstar.authored.procedural-getup.v1"
        version,count,table,strings=struct.unpack_from("<IIQQ",decoded)
        assert version==3 and count==1
        row=table
        joint_count,frames=struct.unpack_from("<II",decoded,row+16)
        assert frames==FRAMES and joint_count>=20
        assert pack_original(role,rig)==raw,("Non-deterministic YCD",role)
        print(role,frames,"frames",joint_count,"keyed joints")
    print("PASS Endorphin original YCD front/back/left/right; NEF8 checksums")
if __name__=="__main__":run()
