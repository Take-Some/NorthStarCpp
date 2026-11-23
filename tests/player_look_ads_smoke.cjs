"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const source=fs.readFileSync(path.join(__dirname,
  "../engine/northstarcpp/resources/sharedAssets/api/camera/playerLook.js"),"utf8")
  .replace(/import \{[^\n]*\} from "@northstar\/engine";\s*/,"");
let ads=false,mode="first_person",yaw=0,pitch=0;
let pointer={x:10,y:-5};
const context={
  PlayerScript:class {get enabled(){return true;} get playing(){return true;}
    install(){return this;}},
  Player:{config:{look:{mouseSensitivity:.0024,
    adsSensitivityMultiplier:.52,maxPitch:1.4}}},
  Camera:{angles:()=>({yaw,pitch}),setAngles:(y,p)=>{yaw=y;pitch=p;},
    mode:()=>mode,setZoom:()=>{}},
  Input:{pointerDelta:()=>pointer,
    firstGamepad:()=>null,mouseDown:()=>ads}
};
vm.runInNewContext(source+"\nthis.testLook=new PlayerLookScript();",context);
context.testLook.start();
context.testLook.update(.016);
assert.ok(Math.abs(yaw-.024)<1e-9);
assert.ok(Math.abs(pitch-.012)<1e-9);
ads=true;
context.testLook.update(.016);
assert.ok(Math.abs(yaw-(.024+.024*.52))<1e-9);
assert.ok(Math.abs(pitch-(.012+.012*.52))<1e-9);
mode="third_person";
context.testLook.update(.016);
assert.ok(Math.abs(yaw-(.024+.024*.52+.024))<1e-9);
assert.ok(Math.abs(pitch-(.012+.012*.52+.012))<1e-9);
console.log("PASS player look: precise ADS sensitivity, normal TPS input");
// TPS free orbit is distinct from right-mouse aiming; release ADS first.
ads=false;
// TPS must accept a full vertical revolution without a hidden pitch clamp.
pointer={x:0,y:-1500}; // +3.6 rad of vertical input
context.testLook.update(.016);
assert.ok(Math.abs(pitch)>1.55,"TPS pitch was still clamped to first-person bounds");
assert.ok(Math.abs(pitch)<=Math.PI,"TPS pitch did not wrap to [-pi,pi]");
pointer={x:0,y:-2000}; // cross the pole again
context.testLook.update(.016);
assert.ok(Math.abs(pitch)>1.55,"TPS pitch stopped rotating after the pole");
assert.ok(Math.abs(pitch)<=Math.PI,"TPS pitch became non-periodic");
pointer={x:3000,y:0}; // horizontal 360-degree orbit remains available
context.testLook.update(.016);
assert.ok(Number.isFinite(yaw) && Math.abs(yaw)>0.1,
    "TPS horizontal orbit was lost");
mode="first_person";
pointer={x:0,y:0};
context.testLook.update(.016);
assert.ok(Math.abs(pitch)<=1.4,"FPS pitch bound was not restored after TPS");
console.log("PASS player look: TPS vertical 360, yaw, mode transition");
