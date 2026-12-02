// Regression: physically delayed, source-bound and recorded spatial thunder.
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const root=path.join(__dirname,"../engine/northstarcpp/resources/sharedAssets/api/sky");
const math=fs.readFileSync(path.join(root,"thunder_acoustics.js"),"utf8");
const audio=fs.readFileSync(path.join(root,"weather_audio.js"),"utf8");
const options={temperatureCelsius:20};
const T=new Function(math+"\nreturn SkyThunderAcoustics;")();
const c=T.speedOfSound(20);
assert.ok(Math.abs(c-343.2)<.35, "20 Celsius must be ~343.2m/s");
assert.ok(Math.abs(T.propagation({x:0,y:0,z:0},{x:c,y:0,z:0},options).delaySeconds-1)<1e-8);
assert.ok(Math.abs(T.propagation({x:0,y:0,z:0},{x:1000,y:0,z:0},options).delaySeconds-1000/c)<1e-8);
assert.equal(T.propagation({x:0,y:0,z:0},{x:0,y:0,z:0}).delaySeconds,0);
assert.ok(T.speedOfSound(30)>T.speedOfSound(0),"Higher temperature increases c");
const tailwind=T.propagation({x:0,y:0,z:0},{x:1000,y:0,z:0},
 {temperatureCelsius:20,wind:{x:10,y:0,z:0}});
const headwind=T.propagation({x:0,y:0,z:0},{x:1000,y:0,z:0},
 {temperatureCelsius:20,wind:{x:-10,y:0,z:0}});
assert.ok(tailwind.delaySeconds<1000/c&&headwind.delaySeconds>1000/c);
assert.throws(()=>T.propagation({x:0,y:0,z:0},{x:NaN,y:0,z:0}));
let seconds=0;
const handlers=new Map();
const Events={available:()=>true,on:(name,fn)=>{handlers.set(name,fn);return ()=>handlers.delete(name);}};
const state={
  windGustiness:0,rainIntensity:0,convectiveClouds:0,lightningFlash:0,
  interiorInfluence:0,isUnderwater:false,
  lightningStrike:{id:0,position:{x:0,y:0,z:0},timeSeconds:0}
};
const observers=[];
const Sky={
 state:()=>({...state}),
 windAt:()=>({xMps:0,yMps:0,zMps:0}),
 setObserver:p=>{observers.push({...p});return true}
};
const Player={eye:()=>({x:1,y:2,z:3})};
const Camera={activeShot:()=>null};
const played=[];
const Audio={
 supportsVoices:()=>true,
 playVoice:args=>{
  assert.equal(args.asset,"audio/weather/thunder_field_cc0.nac");
  assert.equal(args.clip,"thunder_clap");
  assert.deepEqual(args.position,state.lightningStrike.position);
  played.push({seconds,...args});
  return {setGain:()=>{},stop:()=>{}};
 }
};
const Logger={warn:msg=>{throw new Error(msg);}};
const Weather=new Function("Events","Sky","Audio","Logger","Player","Camera",
 math+"\n"+audio+"\nreturn SkyWeatherAudio;")(Events,Sky,Audio,Logger,Player,Camera);
assert.equal(Weather.install(),true);
const tick=handlers.get("update");
assert.equal(typeof tick,"function");
function advance(s) {
 const duration=.02;
 for(let i=0;i<Math.ceil(s/duration);++i){seconds+=duration;tick(duration);}
}
advance(.2);
assert.equal(played.length,0,"Must not play thunder without a lightning strike");
assert.ok(observers.length>0,"Actual listener position must update the sky");
state.lightningStrike={id:1,position:{x:1+c,y:2,z:3},timeSeconds:seconds,resolved:true};
const timestamp=seconds;
advance(.8);
assert.equal(played.length,0,"343m strike must not play before sound arrives");
advance(.3);
assert.equal(played.length,1,"Strike missing after physical arrival");
assert.ok(Math.abs(played[0].seconds-timestamp-1)<.1,"Arrival not ~1s");
assert.equal(Weather.status().lastStrikeId,1);
assert.ok(Math.abs(Weather.status().lastPropagation.delaySeconds-1)<1e-6);
advance(2);
assert.equal(played.length,1,"Re-polling same strike must not duplicate thunder");
state.lightningStrike={id:2,position:{x:1+3*c,y:2,z:3},timeSeconds:seconds,resolved:true};
const timestamp2=seconds;
advance(2.75);
assert.equal(played.length,1,"Far thunder sounded prematurely");
advance(.4);
assert.equal(played.length,2,"3s delayed thunder not played");
assert.ok(Math.abs(played[1].seconds-timestamp2-3)<.1);
Weather.uninstall();
assert.equal(Weather.status().pendingThunder,0);
console.log("PASS SkyThunderAcoustics: Euclidean distance, temperature, wind, spatial NAC, delayed thunder, deduplication");
