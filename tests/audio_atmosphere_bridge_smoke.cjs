const assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path");
const src=fs.readFileSync(path.join(__dirname,"../engine/northstarcpp/resources/sharedAssets/api/core/capabilities.js"),"utf8")+"\n"+
 fs.readFileSync(path.join(__dirname,"../engine/northstarcpp/resources/sharedAssets/api/audio/audio.js"),"utf8");
let played,listener;
const engine={audio:{voices:{supportsVoices:()=>true},
 playback:{playNac:(...args)=>{played=args;return 44}},
 spatial:{setListener:(...args)=>{listener=args;return true}}}};
const Contracts={options:v=>v,number:(v,n,lo,hi)=>{
 if(!Number.isFinite(v)||v<lo||v>hi)throw RangeError(n);
},vector:(v,n)=>{if(!v||![v.x,v.y,v.z].every(Number.isFinite))throw RangeError(n)},
vfs:v=>{if(!v.startsWith("audio/"))throw RangeError("VFS")}};
const Audio=new Function("engine","Contracts",src+"\nreturn Audio;")(engine,Contracts);
assert.equal(Audio.setListener({x:1,y:2,z:3}),true);
assert.deepEqual(listener,[1,2,3,0,0,1,0,1,0]);
const voice=Audio.playVoice({asset:"audio/weather/thunder_field_cc0.nac",
 clip:"thunder_clap",gain:.24,position:{x:1000,y:10,z:4},spatialProfile:"long_range"});
assert.equal(voice.id,44);
assert.deepEqual(played,["audio/weather/thunder_field_cc0.nac","thunder_clap",0,.24,1000,10,4,"long_range"]);
assert.throws(()=>Audio.playVoice({asset:"audio/weather/thunder_field_cc0.nac",
 clip:"thunder_clap",spatialProfile:"long_range"}));
console.log("PASS audio long-range JS/native ABI and listener position");
