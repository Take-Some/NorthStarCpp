"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs");
const vm=require("node:vm");
const path=require("node:path");
const file=path.join(__dirname,"../engine/northstarcpp/resources/sharedAssets/api/northstar/bootstrap.js");
const calls=[];
const engine={ai:{navigation:{
    moveTo(...args){calls.push(["moveTo",...args]);return true;},
    stop(id){calls.push(["stop",id]);return false;},
    isMoving(id){calls.push(["isMoving",id]);return true;}
}}};
const context=vm.createContext({engine});
vm.runInContext(fs.readFileSync(file,"utf8"),context);
const API=vm.runInContext("NorthStar.modules.engine.API",context);
const Navigation=vm.runInContext("NorthStar.modules.engine.Navigation",context);
assert.equal(API.navigation,Navigation);
assert.equal(Navigation.available(),true);
assert.equal(Navigation.moveTo("42",{x:1,y:2,z:3}),true);
assert.equal(Navigation.moveTo({id:"9",alive:true},{x:0,y:1,z:10}),true);
assert.equal(Navigation.stop("42"),false);
assert.equal(Navigation.isMoving("9"),true);
assert.deepEqual(calls,[["moveTo","42",1,2,3],["moveTo","9",0,1,10],
    ["stop","42"],["isMoving","9"]]);
assert.throws(()=>Navigation.moveTo(42,{x:1,y:2,z:3}),/stable positive Pawn ID/);
assert.throws(()=>Navigation.stop({id:"9",alive:false}),/living Pawn/);
assert.throws(()=>Navigation.moveTo("9",{x:Infinity,y:0,z:0}),/finite number/);
engine.ai.navigation=null;
assert.equal(Navigation.available(),false);
assert.throws(()=>Navigation.moveTo("9",{x:1,y:2,z:3}),/ai.navigation.moveTo/);
console.log("PASS Navigation: native-only delegation, validation, capability errors");
