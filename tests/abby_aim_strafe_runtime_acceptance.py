"""Native Abby aimed movement: camera-facing torso + directional YCD legs.

Wraps the input API only in an isolated QA project. Runtime still uses real
V8, actual Jolt capsule movement and the shipped Abby YCD/foot-contact data.
"""
from pathlib import Path
import sys,os
import abby_real_motion_foot_slip_acceptance as qa

qa.QA=qa.QA.replace(
    "const qaTravel={",
    """const originalMouseDown=Input.mouseDown;
Input.mouseDown=function(button){
    if(button===1)return true;
    return originalMouseDown.call(this,button);
};
Factory.script(WeaponController);
const qaTravel={""")
qa.QA=qa.QA.replace("else if(t<3.5)Player.move(1,0);",
                    "else if(t<3.5)Player.move(.7071068,.7071068);")
qa.QA=qa.QA.replace("else if(t<7.1)Player.move(0,-1);",
                    "else if(t<7.1)Player.move(-1,0);")
qa.QA=qa.QA.replace("  const state=Player.motionState();",
    '  if(Camera.mode()!=="first_person")Camera.setMode("first_person",0);\n  const state=Player.motionState();')
qa.QA=qa.QA.replace('if(index===qaTravel.root && ref.includes("turn-"))',
                    'if(index===qaTravel.root && (ref.includes("turn-") || ref.includes("loop-fw-45") || ref.includes("loop-fw-90")))')
os.environ["NORTHSTARCPP_QA_IMPORT_WEAPON_CONTROLLER"]="1"
qa.QA=qa.QA.replace(
    "qaTravel.plays.push({time:qaTravel.elapsed,clip:ref});",
    "qaTravel.plays.push({time:qaTravel.elapsed,clip:ref,mode:Camera.mode(),mouse:Input.mouseDown(1),equipped:!!WeaponController.activePlayer?.equipped});")
qa.QA=qa.QA.replace("    if(t>7.4) {", """    if(t>7.4) {
        const used=(part)=>qaTravel.plays.some(item=>
            item.clip.includes(part) && item.mode==="first_person" &&
            item.mouse && item.equipped);
        if(!used("loop-fw-45") || !used("loop-fw-90"))
            throw Error("Aimed 45/90 direction clips not both used on an equipped Pawn");
""")
os.environ["NORTHSTARCPP_QA_MAX_SLIP_P95"]="0.15"
os.environ["NORTHSTARCPP_QA_CLIP_DIAG"]="1"
if __name__=="__main__":
    qa.run(Path(sys.argv[1]) if len(sys.argv)>1 else
           qa.ROOT/"out/build/northstarcpp_player.exe")
