from pathlib import Path
import subprocess,os,re,json,collections
root=Path(__file__).resolve().parents[2]
game=Path(r"C:\Games\Cyberpunk 2077")
tools=root.parent/"Tools/third_party/WolvenKitCLI"
env=dict(os.environ,DOTNET_ROOT=str(tools/"dotnet10"),DOTNET_ROOT_X64=str(tools/"dotnet10"))
pattern=r"(?i)characters\\(?:common\\hair|garment)\\.*\.(?:mesh|ent|app|hp|mi|mlsetup|mlmask|rig)$"
def scan():
    items={}
    for name in ("content/basegame_4_appearance.archive","content/basegame_4_gamedata.archive","ep1/ep1_2_gamedata.archive"):
        a=game/"archive/pc"/name
        if not a.is_file(): print("MISSING",name);continue
        p=subprocess.run([str(tools/"10.0.0-beta.1/WolvenKit.CLI.exe"),"archive",str(a),"-l","-r",pattern,"-v","Quiet"],env=env,capture_output=True,encoding="utf8",errors="replace",check=True,timeout=90)
        paths={x.strip().lower() for x in p.stdout.splitlines() if re.search(pattern,x.strip())}
        for path in paths:
            parts=path.split("\\"); area=parts[parts.index("garment")+2] if "garment" in parts else "hair"
            item=items.setdefault(path,dict(depotPath=path,area=area,resourceType=Path(path).suffix[1:],archives=[],runtimeSelectable=False))
            item["archives"].append(name)
        print(name,len(paths),flush=True)
    if not items: raise RuntimeError("Empty wardrobe index")
    entries=[items[k] for k in sorted(items)]
    out=root.parent/"TMP/CP77WardrobeRegistry/source_registry.json"
    out.parent.mkdir(parents=True,exist_ok=True)
    tmp=out.with_suffix(".pending")
    tmp.write_text(json.dumps(dict(schema="northstar.cp77.wardrobe.source-index.v1",entries=entries),indent=2)+"\n",encoding="utf8");os.replace(tmp,out)
    print(len(entries),dict(collections.Counter(x["resourceType"] for x in entries)))
if __name__=="__main__":scan()
