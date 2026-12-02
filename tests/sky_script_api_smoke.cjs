"use strict";
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const assert=require("node:assert/strict");

const bundle=fs.readFileSync(path.join(__dirname,"..","engine",
    "northstarcpp","resources","sharedAssets","api",
    "northstar","bootstrap.js"),"utf8");
let native={
    enabled:false,paused:false,sun:true,moon:true,stars:true,clouds:true,
    timeOfDay:12,dayLengthSeconds:1200,latitudeDegrees:42,dayOfYear:172,
    moonPhase:.5,cloudCoverage:.3,cloudSpeed:.015,haze:.2,
    sunIntensity:1,moonIntensity:.25,starDensity:.55,
    sunDirection:{x:0,y:1,z:0},moonDirection:{x:0,y:-1,z:0},
    sunElevationDegrees:90,moonElevationDegrees:-90,
    daylight:1,cloudOffset:0,cloudProfileActive:false,revision:0
};
const records=[];
let cloudProfileXml=null;
let cloudProfileError=null;
const context={engine:{render:{sky:{
    configure(json) {
        records.push(["configure",json]);
        native={...native,...JSON.parse(json),revision:native.revision+1};
        return true;
    },
    setTimeOfDay(hour) {
        records.push(["time",hour]);
        native.timeOfDay=hour;return true;
    },
    reset() {
        native.enabled=false;native.cloudProfileActive=false;
        cloudProfileXml=null;native.revision++;return true;
    },
    advance(seconds) {
        records.push(["advance",seconds]);
        if(!native.paused)
            native.timeOfDay=(native.timeOfDay+seconds*24/native.dayLengthSeconds)%24;
        return true;
    },
    configureTimeCycle(json) {
        const keys=JSON.parse(json);
        records.push(["timecycle",keys]);
        native.timeCycleKeys=keys.length;
        return true;
    },
    clearTimeCycle() {native.timeCycleKeys=0;return true;},
    setTimeCycleModifier(json,seconds) {
        const values=JSON.parse(json);
        records.push(["modifier",values,seconds]);
        native.timeCycleModifierActive=true;
        return true;
    },
    clearTimeCycleModifier(seconds) {
        records.push(["clearModifier",seconds]);
        native.timeCycleModifierActive=false;
        return true;
    },
    configureCloudProfile(xml) {
        records.push(["cloudProfile",xml]);
        if(cloudProfileError)throw cloudProfileError;
        cloudProfileXml=xml;native.cloudProfileActive=true;native.revision++;
        return true;
    },
    exportCloudProfile() {
        records.push(["exportCloudProfile"]);
        return cloudProfileXml;
    },
    clearCloudProfile() {
        records.push(["clearCloudProfile"]);
        cloudProfileXml=null;native.cloudProfileActive=false;native.revision++;
        return true;
    },
    windAt(x,y,z) {
        records.push(["windAt",x,y,z]);
        return {xMps:5,zMps:0,speedMps:5,gustMultiplier:1};
    },
    requestAmbient(x,y,z) {
        records.push(["requestAmbient",x,y,z]);
        return 42;
    },
    pollAmbient(ticket) {
        records.push(["pollAmbient",ticket]);
        return {ticket,sourceRevision:5,daylight:.75,sunIntensity:.3};
    },
    state() {return structuredClone(native);}
}}}};
vm.runInNewContext(bundle,context,{filename:"engine-sky-bootstrap.js"});
const Sky=context.NorthStar.modules.engine.Sky;
assert.strictEqual(context.NorthStar.modules.engine.RenderSky,Sky);
const API=context.NorthStar.modules.engine.API;
assert.equal(typeof Sky,"function");
assert.strictEqual(API.render.sky,Sky,"Nested API.render.sky must reuse canonical Sky module");
assert.strictEqual(API.sky,Sky,"Root API.sky must reuse canonical Sky module");
const configured=Sky.configure({
    enabled:true,timeOfDay:17.5,cloudCoverage:.66,
    clouds:true,stars:true,latitudeDegrees:52,dayOfYear:120,
    windHeadingDegrees:-135,windGustiness:.7
});
assert.equal(configured.enabled,true);
assert.equal(configured.timeOfDay,17.5);
assert.equal(configured.cloudCoverage,.66);
assert.equal(configured.windHeadingDegrees,-135);
assert.equal(configured.windGustiness,.7);
assert.ok(Object.isFrozen(configured));
assert.ok(Object.isFrozen(configured.sunDirection));
assert.equal(records[0][0],"configure");
Sky.setTimeOfDay(6,30);
assert.equal(Sky.timeOfDay,6.5);
API.render.sky.setCloudCoverage(.8);
assert.equal(Sky.state().cloudCoverage,.8);
API.render.sky.setClouds({enabled:true,coverage:.65,speed:.02});
assert.equal(Sky.state().cloudCoverage,.65);
assert.equal(Sky.state().cloudSpeed,.02);
API.render.sky.setClouds(.23);
assert.equal(Sky.state().cloudCoverage,.23);
assert.equal(Sky.exportCloudProfile(),null,"Procedural clouds have no authored XML");
const authoredCloudXml=`<?xml version="1.0"?>
<cloudProfile version="1">
  <layer band="low" enabled="true" bottomKm="1.8" topKm="4.6" coverage="0.41"/>
  <layer band="cirrus" enabled="false" bottomKm="7" topKm="8" coverage="0.25"/>
</cloudProfile>`;
const beforeCloudRevision=Sky.state().revision;
const cloudState=API.sky.configureCloudProfile(authoredCloudXml);
assert.equal(cloudState.cloudProfileActive,true);
assert.ok(Object.isFrozen(cloudState));
assert.ok(cloudState.revision>beforeCloudRevision);
assert.deepEqual(records.at(-1),["cloudProfile",authoredCloudXml],
    "The XML string must reach the native bridge without double JSON encoding");
assert.equal(API.render.sky.exportCloudProfile(),authoredCloudXml);
Sky.setCloudCoverage(.91);
assert.equal(Sky.exportCloudProfile(),authoredCloudXml,
    "Export must read authoring data rather than current weather coverage");
const beforeInvalidCloud=records.length;
assert.throws(()=>Sky.configureCloudProfile({xml:authoredCloudXml}),{name:"TypeError"});
assert.throws(()=>Sky.configureCloudProfile(""),{name:"RangeError"});
assert.throws(()=>Sky.configureCloudProfile(" \n\t"),{name:"RangeError"});
assert.throws(()=>Sky.configureCloudProfile("x".repeat(65537)),{name:"RangeError"});
assert.throws(()=>Sky.configureCloudProfile("é".repeat(32769)),{name:"RangeError"});
assert.throws(()=>Sky.configureCloudProfile("☁".repeat(21846)),{name:"RangeError"});
assert.throws(()=>Sky.configureCloudProfile("🌧".repeat(16385)),{name:"RangeError"});
assert.equal(records.length,beforeInvalidCloud,
    "Invalid or oversized XML must be rejected before calling native code");
cloudProfileError=new Error("Native cloud parser rejected future version");
const beforeFailedRevision=Sky.state().revision;
assert.throws(()=>Sky.configureCloudProfile('<cloudProfile version="2"/>'),
    error=>error===cloudProfileError,"Native validation errors must propagate");
assert.equal(Sky.state().revision,beforeFailedRevision);
assert.equal(Sky.exportCloudProfile(),authoredCloudXml);
cloudProfileError=null;
const clearedCloud=API.render.sky.clearCloudProfile();
assert.equal(clearedCloud.cloudProfileActive,false);
assert.ok(Object.isFrozen(clearedCloud));
assert.equal(Sky.exportCloudProfile(),null);
// The byte limit is inclusive; whitespace padding remains native-parser input.
const boundaryCloudXml=authoredCloudXml+" ".repeat(65536-authoredCloudXml.length);
Sky.configureCloudProfile(boundaryCloudXml);
assert.equal(Sky.exportCloudProfile(),boundaryCloudXml);
Sky.configureCloudProfile(authoredCloudXml);
API.render.sky.setSun({intensity:1.5});
assert.equal(Sky.state().sunIntensity,1.5);
API.render.sky.setMoon({phase:.4,intensity:.7});
assert.equal(Sky.state().moonPhase,.4);
assert.equal(Sky.state().moonIntensity,.7);
API.render.sky.setStars({density:.68});
assert.equal(Sky.state().starDensity,.68);
Sky.pause();
Sky.advance(.5);
assert.equal(Sky.timeOfDay,6.5);
Sky.pause(false);
Sky.advance(.5);
assert.ok(Sky.timeOfDay>6.5);
const midnight={
    sunIntensity:.05,moonIntensity:.8,cloudCoverage:.8,
    fogDensity:.10,haze:.7,starDensity:.9
};
const midday={
    sunIntensity:2,moonIntensity:.05,cloudCoverage:.1,
    fogDensity:.005,haze:.05,starDensity:.05
};
Sky.configureTimeCycle([{hour:12,...midday},{hour:0,...midnight}]);
assert.equal(Sky.state().timeCycleKeys,2);
assert.equal(records.at(-1)[0],"timecycle");
Sky.setTimeCycleModifier(midnight,1);
assert.equal(Sky.state().timeCycleModifierActive,true);
Sky.clearTimeCycleModifier(.5);
assert.equal(Sky.state().timeCycleModifierActive,false);
Sky.clearTimeCycle();
assert.equal(Sky.state().timeCycleKeys,0);
assert.throws(()=>Sky.configureTimeCycle([{hour:24,...midnight}]),{name:"RangeError"});
assert.throws(()=>Sky.setTimeCycleModifier({...midday,fogDensity:2}),{name:"RangeError"});
const wind=Sky.windAt({x:17,y:2,z:-8});
assert.equal(wind.xMps,5);
assert.ok(Object.isFrozen(wind));
assert.deepEqual(records.at(-1),["windAt",17,2,-8]);
assert.throws(()=>Sky.windAt({x:0,y:0,z:Infinity}),{name:"RangeError"});
const ambientTicket=Sky.requestAmbient({x:3,y:4,z:5});
assert.equal(ambientTicket,42);
assert.equal(Sky.pollAmbient(ambientTicket).sourceRevision,5);
assert.throws(()=>Sky.requestAmbient({x:NaN,y:0,z:0}),{name:"RangeError"});
assert.throws(()=>Sky.pollAmbient(0),{name:"RangeError"});
assert.throws(()=>Sky.configure({cloudCoverage:1.5}),{name:"RangeError"});
assert.throws(()=>Sky.configure({windHeadingDegrees:361}),{name:"RangeError"});
assert.throws(()=>Sky.configure({windGustiness:-.1}),{name:"RangeError"});
assert.throws(()=>Sky.configure({timeOfDay:24}),{name:"RangeError"});
assert.throws(()=>Sky.configure({invalidSetting:1}),{name:"RangeError"});
assert.throws(()=>API.render.sky.setClouds({wrong:1}),{name:"RangeError"});
assert.throws(()=>API.render.sky.setClouds({coverage:5}),{name:"RangeError"});
assert.throws(()=>API.render.sky.setSun({intensity:NaN}),{name:"RangeError"});
assert.throws(()=>API.render.sky.setMoon({phase:-1}),{name:"RangeError"});
assert.throws(()=>API.render.sky.setStars({density:3}),{name:"RangeError"});
assert.throws(()=>Sky.setTimeOfDay(24),{name:"RangeError"});
const skySource=Sky.configure({mode:"hybrid",drawable:"worlds/night.ydd@clouds"});
assert.equal(skySource.mode,"hybrid");
assert.equal(skySource.drawable,"worlds/night.ydd@clouds");
assert.throws(()=>Sky.configure({mode:"invalid"}),{name:"RangeError"});
assert.throws(()=>Sky.configure({drawable:123}),{name:"TypeError"});
assert.throws(()=>Sky.configure({preset:123}),{name:"TypeError"});
Sky.reset();
assert.equal(Sky.state().enabled,false);
assert.equal(Sky.state().cloudProfileActive,false);
assert.equal(Sky.exportCloudProfile(),null);
console.log("PASS engine.render.sky JS: registry, native bridge, clock, cloud persistence, UTF-8 limits, pause, immutable state, validation");
