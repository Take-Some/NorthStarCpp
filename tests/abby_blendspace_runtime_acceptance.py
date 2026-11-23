"""Native V8 + Vulkan + Jolt end-to-end authored Blend2D graph acceptance.

Uses a temporary AbbyPistolDemo project copy and a populated graph in the
relocated resource namespace; no player, prefab or original YCD is rewritten.
"""
from pathlib import Path
import shutil
import abby_real_motion_foot_slip_acceptance as qa
from tools.qa import migrate_legacy_character_prefabs as migration
from qa_blendspace_scene_staging import add_abby_foot_ik_to_temp_scene
import sys,os

# All migration reversals occur exclusively in the temporary QA copy,
# never in Projects/ or sharedAssets.
def prepare_abby(project:Path):
    relocated=qa.ROOT/"engine/northstarcpp/resources/sharedAssets/characters/tmp/abby"
    if not (relocated/"animations/mm-explore.ycd").exists():
        raise RuntimeError("Relocated Abby assets unavailable: no rig-parity QA")
    target=project/"assets/characters/abby"
    shutil.copytree(relocated,target,dirs_exist_ok=True)
    active=target/"animations/locomotion_2d.nagraph.xml"
    canonical=qa.ROOT/"engine/northstarcpp/resources/sharedAssets/characters/abby/animations/locomotion_2d.nagraph.xml"
    source=active if active.exists() else canonical
    content=source.read_text("utf-8").replace(
        "characters/tmp/abby/animations/","characters/abby/animations/")
    active.write_text(content,encoding="utf-8")
    config=project/"assets/scripts/playerConfig.js"
    current=config.read_text("utf-8")
    current=current.replace("prefabs/characters/female_urban_01.nprefab",
                            "prefabs/characters/abby.nprefab")
    config.write_text(current,encoding="utf-8")
    migration.OLD_MODEL=migration.NEW_MODEL
    migration.NEW_MODEL=b"characters/abby/models/abby.ydd"
    migration.OLD_PREFAB=migration.NEW_PREFAB
    migration.NEW_PREFAB=b"prefabs/characters/abby.nprefab"
    scene=project/"main.nscn"
    binary,changes=migration.reencode_scene(scene.read_bytes())
    if changes<2:
        raise RuntimeError("Staged scene did not restore native Abby mesh+prefab")
    scene.write_bytes(binary)
    add_abby_foot_ik_to_temp_scene(scene)

graph="characters/abby/animations/locomotion_2d.nagraph.xml"

if os.environ.get("NORTHSTARCPP_QA_BASELINE")!="1":
    qa.QA=qa.QA.replace(
    '    const state=Player.motionState();',
    '''    if(t>.5 && !qaTravel.graphLoaded) {\n       Scene.setAnimationGraph(qaTravel.root,"characters/abby/animations/locomotion_2d.nagraph.xml");\n       qaTravel.graphLoaded=true;\n    }\n    const state=Player.motionState();
    if(state && qaTravel.root>=0) {
       const v=state.relativeVelocity ?? state.velocity;
       const pose=Scene.get(qaTravel.root);
       const yaw=(pose?.rotation?.y??0)*Math.PI/180;
       // The source BlendSpace is expressed in the mesh's LOCAL frame.
       const localX=Math.cos(yaw)*v.x-Math.sin(yaw)*v.z;
       const localZ=Math.sin(yaw)*v.x+Math.cos(yaw)*v.z;
       Scene.setAnimationGraphParameter(qaTravel.root,"localX",localX);
       Scene.setAnimationGraphParameter(qaTravel.root,"localZ",localZ);
    }''')
os.environ["NORTHSTARCPP_QA_MAX_SLIP_P95"]="0.30"
if os.environ.get("NORTHSTARCPP_QA_STRICT")=="1":
    os.environ["NORTHSTARCPP_QA_MAX_SLIP_P95"]="0.10"
    os.environ["NORTHSTARCPP_QA_MIN_PLANTED_DUTY"]="0.15"
if __name__=="__main__":
    qa.run(Path(sys.argv[1]) if len(sys.argv)>1 else
           qa.ROOT/"out/build/northstarcpp_player.exe",timeout=95,
           prepare_project=prepare_abby)
