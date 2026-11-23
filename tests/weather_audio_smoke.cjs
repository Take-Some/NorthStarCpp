"use strict";
const fs=require("fs"),vm=require("vm"),assert=require("assert"),path=require("path");
const base=path.resolve(__dirname,"../engine/northstarcpp/resources/sharedAssets/api");
const source=fs.readFileSync(path.join(base,"sky/weather_audio.js"),"utf8");
function harness(fail=false){
 const listeners={},plays=[],stopped=[],gains=[],warnings=[];
 let sky={enabled:true,preset:"clear",windGustiness:0,rainIntensity:0,lightningFlash:0,interiorInfluence:0,isUnderwater:false};
 const voice=()=>({stop(){stopped.push(true)},setGain(v){gains.push(v)}});
 const fake={
   Events:{available:()=>true,on:(name,fn)=>{listeners[name]=fn;return()=>{delete listeners[name]}}},
   Audio:{supportsVoices:()=>true,playVoice:(args)=>{if(fail)throw Error("missing bank");plays.push(args);return voice()}},
   Sky:{state:()=>sky},
   Logger:{warn:(s)=>warnings.push(s)},
 };
 vm.createContext(fake);
 vm.runInContext(source+"\n globalThis.Controller=SkyWeatherAudio;",fake);
 return {driver:fake.Controller,listeners,plays,stopped,gains,warnings,sky:set=>{sky=set}};
}
function advance(h,n,dt=.1){for(let i=0;i<n;i++)h.listeners.update(dt)}
const h=harness();assert(h.driver.install());assert(h.driver.install());
assert.equal(Object.keys(h.listeners).length,2,"duplicate subscriptions");
h.sky({preset:"storm",windGustiness:.9,rainIntensity:.9,lightningFlash:0});
advance(h,20);
assert(h.plays.some(p=>p.clip==="wind_gust"),"wind never started");
assert(h.plays.some(p=>p.clip==="weather_06B8CE61"),"rain never started");
const initial=h.plays.length;
h.sky({preset:"storm",windGustiness:.9,rainIntensity:.9,lightningFlash:1});
advance(h,40);
assert(h.plays.some(p=>p.clip.startsWith("lightning_strike_")),"lightning not triggered");
assert(h.plays.some(p=>p.clip.startsWith("thunder_roll_")),"thunder not triggered");
const lightning=h.plays.filter(p=>p.clip.startsWith("lightning_strike_")).length;
advance(h,100);
assert.equal(h.plays.filter(p=>p.clip.startsWith("lightning_strike_")).length,lightning,"flash retriggered every frame");
h.sky({preset:"clear",windGustiness:0,rainIntensity:0,lightningFlash:0});
advance(h,65);assert(h.stopped.length>=2,"ambient voices leaked on clear");
assert(h.driver.status().installed);h.listeners.stop();assert(!h.driver.status().installed);
const m=harness(true);m.driver.install();m.sky({preset:"storm",windGustiness:1,rainIntensity:1,lightningFlash:0});
advance(m,20);assert(m.warnings.length===1,"missing local content logged multiple times");
console.log("PASS weather audio state mixing, lightning synchronization, voice cleanup, missing asset fallback");
