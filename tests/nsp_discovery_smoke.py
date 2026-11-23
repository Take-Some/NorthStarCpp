#!/usr/bin/env python3
"""Build isolated extra .nsp packages and validate discovered VFS precedence."""
from __future__ import annotations
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools.pack_nsp import pack, verify, publish_groups

def main() -> int:
    if len(sys.argv) != 4:
        return 2
    binary = Path(sys.argv[1]).resolve()
    provider = Path(sys.argv[2]).resolve()
    with tempfile.TemporaryDirectory(prefix="northstar-nsp-archive-") as tmp:
        root=Path(tmp)
        archives=root/"archive"
        archives.mkdir()
        shared=root/"shared"
        for name, content in (
            ("audio/test.nac", b"audio"),
            ("textures/test.ytd", b"texture"),
            ("models/skydome.ydd", b"skydome"),
            ("ui/test.nui", b"system"),
            ("api/test.js", b"api")):
            destination=shared/name
            destination.parent.mkdir(parents=True,exist_ok=True)
            destination.write_bytes(content)
        results=publish_groups(shared,archives)
        if len(results)!=5 or any(verify(result[3])[0]!=1 for result in results):
            raise RuntimeError("NSP group publication failed")
        for name, content in (("alpha.nsp", b"first"), ("zeta.nsp", b"last")):
            source=root/("source-"+name)
            target=source/"data"/"pack_order.txt"
            target.parent.mkdir(parents=True)
            target.write_bytes(content)
            pack(source,archives/name)
            verify(archives/name)
        project=root/"project"
        (project/"data").mkdir(parents=True)
        (project/"data"/"pack_order.txt").write_bytes(b"project")
        env=os.environ.copy()
        env["NORTHSTARCPP_ASSETS_PLUGIN"]=str(provider)
        result=subprocess.run([str(binary),str(archives),str(project)],
                              env=env,capture_output=True,text=True,timeout=30)
        print(result.stdout)
        if result.stderr: print(result.stderr,file=sys.stderr)
        return result.returncode

if __name__=="__main__":
    sys.exit(main())
