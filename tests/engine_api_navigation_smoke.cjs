"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs");
const vm=require("node:vm");
const path=require("node:path");
const file=path.join(__dirname,"../engine/northstarcpp/resources/sharedAssets/api/northstar/bootstrap.js");
const calls=[];
let groupResult={leader:"10",followers:["9","42"],formation:"pairs",spacing:2};
let statusResult={state:"waiting",hasGoal:true,partial:false,
    waypointIndex:0,waypointCount:0,goal:{x:1,y:2,z:3}};
const engine={ai:{navigation:{
    moveTo(...args){calls.push(["moveTo",...args]);return true;},
    setGroup(...args){calls.push(["setGroup",...args]);return true;},
    getGroup(id){assert.equal(this,service);calls.push(["getGroup",id]);return groupResult;},
    removeFromGroup(id){assert.equal(this,service);calls.push(["removeFromGroup",id]);return true;},
    disbandGroup(id){assert.equal(this,service);calls.push(["disbandGroup",id]);return false;},
    status(id){assert.equal(this,service);calls.push(["status",id]);return statusResult;},
    stop(id){calls.push(["stop",id]);return false;},
    isMoving(id){calls.push(["isMoving",id]);return true;}
}}};
const service=engine.ai.navigation;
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
calls.length=0;
assert.throws(()=>Navigation.moveTo(42,{x:1,y:2,z:3}),/stable positive Pawn ID/);
assert.throws(()=>Navigation.stop({id:"9",alive:false}),/living Pawn/);
assert.throws(()=>Navigation.moveTo("9",{x:Infinity,y:0,z:0}),/finite number/);
assert.equal(Navigation.setGroup("10",["9",{id:"42",alive:true}],{formation:"pairs",spacing:2}),true);
assert.deepEqual(calls.pop(),["setGroup","10","pairs",2,"9","42"]);
assert.equal(Navigation.setGroup("10",[]),true);
assert.deepEqual(calls.pop(),["setGroup","10","column",1.6]);
assert.throws(()=>Navigation.setGroup("10",["9","9"]),/distinct/);
assert.throws(()=>Navigation.setGroup("10",["10"]),/distinct/);
assert.throws(()=>Navigation.setGroup("10",new Array(9).fill("9")),/eight/);
assert.throws(()=>Navigation.setGroup("10",["9"],{formation:"circle"}),/formation/);
assert.throws(()=>Navigation.setGroup("10",["9"],{spacing:0}));
assert.throws(()=>Navigation.setGroup("10",["9"],{spacing:NaN}));
assert.throws(()=>Navigation.setGroup("10",["9"],{spacing:9}));
assert.throws(()=>Navigation.setGroup("10",new Array(1)),/Pawn ID/);
assert.equal(calls.length,0,"Invalid requests must not reach the native service");

// Native query snapshots remain objects/null, and retain full-width string IDs.
assert.equal(Navigation.getGroup({id:"42",alive:true}),groupResult);
assert.deepEqual(calls.pop(),["getGroup","42"]);
groupResult=null;
assert.equal(Navigation.getGroup("9"),null);
assert.deepEqual(calls.pop(),["getGroup","9"]);
assert.equal(Navigation.removeFromGroup("42"),true);
assert.deepEqual(calls.pop(),["removeFromGroup","42"]);
assert.equal(Navigation.disbandGroup({id:"9",alive:true}),false);
assert.deepEqual(calls.pop(),["disbandGroup","9"]);
for(const state of ["idle","waiting","moving","blocked","arrived","paused"]) {
    statusResult={state,hasGoal:!["idle","arrived"].includes(state),
        partial:state==="moving",waypointIndex:0,waypointCount:state==="moving"?2:0,
        goal:state==="idle"?null:{x:1,y:2,z:3}};
    assert.equal(Navigation.status("42"),statusResult);
    assert.deepEqual(calls.pop(),["status","42"]);
}
assert.equal(Navigation.status("18446744073709551615"),statusResult);
assert.deepEqual(calls.pop(),["status","18446744073709551615"]);
for(const method of ["getGroup","removeFromGroup","disbandGroup","status","stop","isMoving"]) {
    for(const id of ["0","01","-1","1.5","1\n","","18446744073709551616","99999999999999999999"])
        assert.throws(()=>Navigation[method](id),/Pawn ID|64-bit range/);
    assert.throws(()=>Navigation[method]({id:"9",alive:false}),/living Pawn/);
}
assert.throws(()=>Navigation.moveTo("18446744073709551616",{x:0,y:0,z:0}),/64-bit range/);
assert.throws(()=>Navigation.setGroup("10",["18446744073709551616"]),/64-bit range/);
assert.equal(calls.length,0,"Rejected IDs must never be rounded or sent to native code");

// A missing optional binding is independently reported, even if moveTo exists.
for(const method of ["getGroup","removeFromGroup","disbandGroup","status"]) {
    const saved=service[method];
    delete service[method];
    assert.throws(()=>Navigation[method]("9"),error=>
        error.code==="CAPABILITY_UNAVAILABLE" && error.capability==="ai.navigation."+method);
    service[method]=saved;
}
const nativeFailure=new Error("Pawn already belongs to another group");
service.setGroup=()=>{throw nativeFailure;};
assert.throws(()=>Navigation.setGroup("10",["9"]),error=>error===nativeFailure);
engine.ai.navigation=null;
assert.throws(()=>Navigation.setGroup("10",[]),/ai.navigation.setGroup/);
for(const method of ["getGroup","removeFromGroup","disbandGroup","status","stop","isMoving"])
    assert.throws(()=>Navigation[method]("9"),new RegExp("ai.navigation."+method));
assert.equal(Navigation.available(),false);
assert.throws(()=>Navigation.moveTo("9",{x:1,y:2,z:3}),/ai.navigation.moveTo/);
console.log("PASS Navigation: native delegation, groups/status, 64-bit IDs, validation, capability errors");
