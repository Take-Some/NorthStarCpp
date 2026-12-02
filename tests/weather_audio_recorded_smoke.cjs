// Source-bound CC0 weather audio regression.
const assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path");
const base=path.join(__dirname,"../engine/northstarcpp/resources/sharedAssets/api/sky");
const math=fs.readFileSync(path.join(base,"thunder_acoustics.js"),"utf8");
const driver=fs.readFileSync(path.join(base,"weather_audio.js"),"utf8");
const callbacks=new Map();
const Events={available:()=>true,on:(e,fn)=>{callbacks.set(e,fn);return ()=>callbacks.delete(e);}};
let state={windGustiness:1,rainIntensity:1,convectiveClouds:1,lightningFlash:0,
  interiorInfluence:0,isUnderwater:false,
  lightningStrike:{id:0,position:{x:0,y:0,z:0},timeSeconds:0}};
const Sky={state:()=>({...state}),windAt:()=>({xMps:0,yMps:0,zMps:0}),setObserver:()=>true};
const Player={eye:()=>({x:0,y:2,z:0})},Camera={activeShot:()=>null};
const records=[];
const Audio={supportsVoices:()=>true,playVoice:a=>{
  assert.equal(a.asset,"audio/weather/thunder_field_cc0.nac");
  assert.equal(a.clip,"thunder_clap");
  assert.equal(a.spatialProfile,"long_range");
  assert.deepEqual(a.position,state.lightningStrike.position);
  records.push(a);return {stop(){},setGain(){}};
}};
const Logger={warn:()=>{}};
const construct=audio=>new Function("Events","Sky","Audio","Logger","Player","Camera",
 math+"\n"+driver+"\nreturn SkyWeatherAudio;")(Events,Sky,audio,Logger,Player,Camera);
const weather=construct(Audio);
assert.equal(weather.install(),true);
const step=callbacks.get("update");
for(let i=0;i<100;i++)step(.02);
assert.equal(records.length,0,"No phantom weather sound without located source");
state.lightningFlash=.9;
for(let i=0;i<10;i++)step(.02);
assert.equal(records.length,0,"A global flash alone has no location");
state.lightningStrike={id:1,position:{x:343.2,y:2,z:0},timeSeconds:2.2,resolved:false};
for(let i=0;i<60;i++)step(.02);
assert.equal(records.length,0,"Unresolved contact must stay silent");
state.lightningStrike={id:1,position:{x:343.2,y:2,z:0},timeSeconds:2.2,resolved:true};
for(let i=0;i<55;i++)step(.02);
assert.equal(records.length,1,"CC0 spatial thunder must arrive after ~1s");
assert.ok(weather.status().lastPropagation.delaySeconds>.99);
for(let i=0;i<60;i++)step(.02);
assert.equal(records.length,1,"Duplicate thunder for one strike ID");
weather.enable(false);weather.uninstall();
let attempts=0;
const missing=construct({supportsVoices:()=>true,playVoice:()=>{++attempts;throw Error("Bank absent")}});
missing.install();
state.lightningStrike={id:2,position:{x:343.2,y:2,z:0},timeSeconds:4,resolved:true};
for(let i=0;i<75;i++)callbacks.get("update")(.02);
assert.equal(attempts,1,"Do not retry missing bank every tick");
assert.equal(missing.status().available,false);
missing.uninstall();
console.log("PASS source-bound recorded weather audio: spatial CC0 thunder, propagation, dedup, missing-bank fallback");
