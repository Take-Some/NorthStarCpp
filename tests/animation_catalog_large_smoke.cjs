"use strict";
const fs=require("node:fs"),vm=require("node:vm"),path=require("node:path");
const assert=require("node:assert/strict");
const prefix="characters/ellie/animations/";
const files=new Map();
const index=['<AnimationLibrary version="1">'];
for(let group=0;group<5;group++){
  const file=prefix+"bank_"+group+".xml";
  index.push('<Include src="'+file+'"/>');
  const clips=['<AnimationLibrary version="1">'];
  for(let j=0;j<256;j++){
    const n=group*256+j;
    clips.push('<Animation name="clip_'+n+'" source="'+prefix+
      'clip_'+n+'.ycd" clip="clip_'+n+'"/>');
  }
  clips.push("</AnimationLibrary>");
  files.set(file,clips.join("\n"));
}
index.push("</AnimationLibrary>");
files.set(prefix+"animations.xml",index.join("\n"));
const sandbox={engine:{assets:{animations:{readManifest(file){
  if(!files.has(file))throw Error("Missing manifest "+file);
  return files.get(file);
}}}},Assets:{readAnimationManifest:file=>{if(!files.has(file))throw Error('Missing manifest '+file);return files.get(file);}},EngineCapabilityError:Error};
const source=fs.readFileSync(path.join(__dirname,
  "../engine/northstarcpp/resources/sharedAssets/api/character/services.js"),"utf8");
vm.runInNewContext(source+"\nthis.Loader=AnimationCatalog;",sandbox);
const entries=sandbox.Loader.load(prefix+"animations.xml");
assert.equal(entries.length,1280);
assert.equal(entries.at(-1).clip,"clip_1279");
assert.strictEqual(sandbox.Loader.load(prefix+"animations.xml"),entries);
console.log("PASS 1280 YCD references across five XML library banks");
