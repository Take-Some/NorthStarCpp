"""Regression test: real Player V8 prefab hot-swap (not Node mocks)."""
from pathlib import Path
import shutil, subprocess, tempfile, re
ROOT=Path(__file__).resolve().parents[1]
PROJECT=ROOT.parent/"Projects/CharacterSwitchLab"
PLAYER=ROOT/"out/build/northstarcpp_player.exe"
PROBE="""
class RuntimeSwapProbe extends Script {
 start() {
  Logger.info("[SWAP_QA] begin instance="+visual.holder?.root.index);
  for (const id of ["ellie","isaac","abby"]) {
   try {
    const prior=visual.holder?.root.index;
    const c=Player.switchCharacter("prefabs/characters/"+id+".nprefab");
    visual.update(0.016);
    const after=visual.holder?.root.index;
    if(!Number.isInteger(after)||after===prior)throw Error("visual unchanged");
    Logger.info("[SWAP_QA] PASS "+id+" entity="+after+
                " ycd="+c.resources.animations.length);
   }catch(e){Logger.warn("[SWAP_QA] FAIL "+id+" "+String(e?.stack??e));}
  }
 }
}
Factory.script(RuntimeSwapProbe);
"""
def main():
    if not PLAYER.is_file():raise RuntimeError("Player is not built")
    original=(PROJECT/"assets/scripts/main.js").read_text("utf8")
    anchor="Factory.script(PlayerCharacterVisual);"
    assert original.count(anchor)==1
    modified=original.replace(anchor,
        "const visual=Factory.script(PlayerCharacterVisual);")+"\n"+PROBE
    with tempfile.TemporaryDirectory(prefix="character-switch-",
                                     dir=ROOT/"out") as temp:
        d=Path(temp)
        (d/"assets/scripts").mkdir(parents=True)
        (d/"assets/ui").mkdir(parents=True)
        for file in ("main.nscn","northstarcpp.project.json","jsconfig.json"):
            shutil.copy2(PROJECT/file,d/file)
        shutil.copy2(PROJECT/"assets/scripts/playerConfig.js",
                     d/"assets/scripts/playerConfig.js")
        shutil.copy2(PROJECT/"assets/ui/character_lab.nui",
                     d/"assets/ui/character_lab.nui")
        (d/"assets/scripts/main.js").write_text(modified,encoding="utf8")
        args=[str(PLAYER),"--runtime-init-smoke","--scene",str(d/"main.nscn"),
              "--shared-assets",
              str(ROOT/"engine/northstarcpp/resources/sharedAssets")]
        proc=subprocess.run(args,cwd=ROOT,capture_output=True,text=True,
                            encoding="utf8",errors="replace",timeout=30)
    output=proc.stdout+"\n"+proc.stderr
    passing=re.findall(r"\[SWAP_QA\] PASS (ellie|isaac|abby) entity=(\d+) ycd=(\d+)",output)
    # The runtime duplicates script logs for two sinks: consolidate per actor.
    passed={name:(int(entity),int(ycd)) for name,entity,ycd in passing}
    failed=any("[SWAP_QA] FAIL" in x for x in output.splitlines())
    if proc.returncode!=0 or failed or set(passed)!={"ellie","isaac","abby"} or (
        [passed[k][1] for k in ("ellie","isaac","abby")] != [17,17,30]
    ) or len({x[0] for x in passed.values()})!=3:
        details="\n".join(x for x in output.splitlines() if
                          "[SWAP_QA]" in x or "status=FAIL" in x)
        raise RuntimeError("Native runtime switch regression:\n"+details[-5000:])
    for name in ("ellie","isaac","abby"):
        print("PASS",name,"entity",passed[name][0],"YCD",passed[name][1])
    print("PASS real V8 hot-swap, native visual replacement")
if __name__=="__main__":main()
