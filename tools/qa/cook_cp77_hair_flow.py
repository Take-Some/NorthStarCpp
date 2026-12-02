"""Pack the original RED4 long-hair flow map once for all compatible cards."""
from pathlib import Path
import hashlib,json
from tools.qa import cook_character_wardrobe as w
from tools.qa import build_cp77_distinct_hd_npcs as mat
PREFIX="characters/wardrobe/materials/common_hair_flow"
REF=PREFIX+"/flow.ytd@long_flow"
def cook():
    root=w.ROOT.parent/"TMP/CP77MalePopulation/hair_dependencies"
    sources=list((root/"png").rglob("hh_long01_flow01_d.png"))
    originals=list(root.rglob("hh_long01_flow01_d.xbm"))
    assert len(sources)==len(originals)==1
    source=sources[0];original=originals[0]
    stage=root/"native_flow";stage.mkdir(exist_ok=True)
    dst=stage/"flow.ytd"
    ytd=w.ROOT.parent/"Tools/toolbelt/first_party/northstar/ytd_packer/bin/northstar-ytd-packer.exe"
    mat.run([ytd,"pack","--texture","long_flow="+str(source),"--linear-entry","long_flow","--output",dst],timeout=60)
    mat.run([ytd,"validate","--input",dst])
    mat.install(dst,w.SH/PREFIX/dst.name)
    w.save(PREFIX+"/import.json",(json.dumps(dict(source=original.name,sha256=hashlib.sha256(original.read_bytes()).hexdigest(),pngSha256=hashlib.sha256(source.read_bytes()).hexdigest(),interpretation="experimental signed RG UV direction; not verified RED4 decode",linear=True),indent=2)+"\n").encode())
    return REF
if __name__=="__main__":print(cook())
