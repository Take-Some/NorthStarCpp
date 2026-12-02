const assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path");
const root=path.resolve(__dirname,"../engine/northstarcpp/resources/sharedAssets/api");
const read=f=>fs.readFileSync(path.join(root,f),"utf8");
const catalogSources=JSON.parse(read("manifest.json")).modules
 .filter(name=>name.startsWith("character/wardrobe_catalog"))
 .map(read).join("");
let next=0,fail=false,destroyed=0,params=[],equips=[];
const Factory={prefab(){const actor={id:String(++next),index:next,alive:true};return {root:actor,destroy(){actor.alive=false;destroyed++;}};}};
const Character={appearance:{unequip(index,slot){assert.equal(slot,"Hair");return "characters/_appearance/test.ydd";},equip(index,slot,model){equips.push({index,slot,model});return fail?"":"characters/_appearance/test.ydd";}}};
const Scene={setAnimationGraph(i,g){assert(g.endsWith(".nagraph.xml"));},setAnimationGraphParameter(...v){params.push(v);}};
const Pop=new Function("Factory","Character","Scene",read("core/contracts.js")+read("character/population_catalog.js")+catalogSources+read("character/wardrobe.js")+read("character/population.js")+";return CharacterPopulation")(Factory,Character,Scene);
const a=new Pop({seed:19}),b=new Pop({seed:19});
assert.equal(a.capacity,12);const ids=Array.from({length:36},()=>a.nextPreset().id);
assert.deepEqual(ids,Array.from({length:36},()=>b.nextPreset().id));
for(let n=0;n<36;n+=12)assert.equal(new Set(ids.slice(n,n+12)).size,12);
for(let n=1;n<ids.length;n++)assert.notEqual(ids[n],ids[n-1]);
assert.equal(new Pop({includeCandidates:true}).capacity,18);
assert.throws(()=>new Pop({rig:"male_base"}),RangeError);
const x=a.spawn({x:0,y:0,z:0});assert.equal(a.size,1);
assert(x.look.items&&x.look.visualVerified===false);
assert.deepEqual(equips.map(({slot,model})=>[slot,model]),Object.entries(x.look.slots));
assert(equips.every(e=>e.model.startsWith("characters/wardrobe/")));
const legacy=new Pop({seed:19,randomize:false});
assert(!legacy.nextLook().items);

a.setMotion(x.actor,{speed:1.48,action:"upstairs"});a.setMotion(x.actor,{speed:1.48,action:"downstairs"});
assert.deepEqual(params.map(v=>v.slice(1)),[["speed",1.48],["upstairs",1],["upstairs",0],["downstairs",1]]);
assert.throws(()=>b.setMotion(x.actor,{speed:1}),/foreign/);
assert(a.despawn(x.actor));assert.equal(a.size,0);
fail=true;assert.throws(()=>a.spawn({x:0,y:0,z:0}),/rejected/);assert.equal(a.size,0);assert.equal(destroyed,2);
fail=false;a.spawn({x:1,y:0,z:1});a.clear();assert.equal(a.size,0);
console.log("PASS population deterministic bags, candidate gates, rig exclusion, native delegation, rollback, ownership");

const male=new Pop({rig:"male_base_deformation_driven",includeCandidates:true});
const m=male.spawn({x:0,y:0,z:0});
assert(m.look.candidate);if(m.look.items.Hair)assert(m.look.slots.Hair.includes("male_"));
assert.throws(()=>male.setMotion(m.actor,{action:"upslope"}),/unavailable/);
male.setMotion(m.actor,{speed:1.48,action:"upstairs"});male.clear();
console.log("MALE_CANDIDATE_POPULATION_PASS");
