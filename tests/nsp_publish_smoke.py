#!/usr/bin/env python3
from pathlib import Path
import sys
import tempfile
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.pack_nsp import publish_active,resolve_active,verify

def main():
    with tempfile.TemporaryDirectory(prefix="nsp-publish-") as directory:
        root=Path(directory)
        source=root/"source"
        source.mkdir()
        pointer=root/"archive"/"northstar_shared.active"
        asset=source/"probe.txt"
        asset.write_bytes(b"ALPHA")
        _,_,old=publish_active(source,pointer)
        original=old.read_bytes()
        if resolve_active(pointer)!=old:return 1
        asset.write_bytes(b"BETA!")
        _,_,new=publish_active(source,pointer)
        if new==old or resolve_active(pointer)!=new:return 2
        if old.read_bytes()!=original:return 3
        if verify(pointer)[0]!=1 or verify(old)[0]!=1:return 4
        if publish_active(source,pointer)[2]!=new:return 5
        bad=root/"bad.active"
        bad.write_text("../../escape.nsp",encoding="ascii")
        try:resolve_active(bad)
        except ValueError:pass
        else:return 6
        print("NSP versioned publish and validation: PASS")
    return 0

if __name__=="__main__":
    raise SystemExit(main())
