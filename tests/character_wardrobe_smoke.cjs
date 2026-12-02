const assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path");
const shared=path.resolve(__dirname,"../engine/northstarcpp/resources/sharedAssets");
const read=f=>fs.readFileSync(path.join(shared,"api",f),"utf8");
const catalogSources=JSON.parse(read("manifest.json")).modules
 .filter(name=>name.startsWith("character/wardrobe_catalog"))
 .map(read).join("");
const {Wardrobe,Catalog}=new Function(catalogSources+read("character/wardrobe.js")+";return {Wardrobe:CharacterWardrobe,Catalog:WardrobeCatalog}")();
const a=new Wardrobe({seed:934}),b=new Wardrobe({seed:934}),all=new Wardrobe({seed:934,includeCandidates:true});
assert.equal(Catalog.hairProfiles.length,36);
assert(Catalog.hairProfiles.every(p=>p.candidate===true&&p.runtimeSelectable===false));
assert.equal(a.list().length,38);assert.equal(all.list().length,Catalog.items.filter(x=>x.rig==="female_base").length);
assert.equal(all.list().filter(x=>x.id.startsWith("cp77_")).length,13);
assert.throws(()=>new Wardrobe({rig:"male_base"}),RangeError);
const items=new Map(Catalog.items.map(x=>[x.id,x]));
const bundles=new Map(Catalog.bundles.map(x=>[x.model,x]));
const distinct=new Set(),seen=new Set();let last=null;
for(let i=0;i<10000;i++){
 const x=a.generate();assert.deepEqual(x,b.generate());assert.notEqual(x.id,last);last=x.id;
 assert.equal(x.visualVerified,false);assert.equal(x.candidate,false);
 assert(Object.isFrozen(x)&&Object.isFrozen(x.items)&&Object.isFrozen(x.slots));
 for(const slot of ["Head","Hair","UpperBody","LowerBody","Footwear"]){
  const v=items.get(x.items[slot]);assert.equal(v.category,slot);assert.equal(v.rig,x.rig);assert.equal(x.slots[slot],v.model);
 }
 if(x.items.Headwear)assert.equal(items.get(x.items.Hair).hairFit,"short");
 const accessories=["Headwear","Eyewear","Neckwear"].map(k=>x.items[k]).filter(Boolean).sort();
 if(accessories.length)assert.deepEqual(bundles.get(x.slots.Accessories).components,accessories);
 else assert(!Object.hasOwn(x.slots,"Accessories"));
 for(const id of Object.values(x.items))if(id)seen.add(id);
 for(const model of Object.values(x.slots))assert(fs.existsSync(path.join(shared,model)));
 distinct.add(x.id);
}
assert.equal(seen.size,29);assert(distinct.size>3000);
const candidate=new Set(Array.from({length:1000},()=>all.generate().items.UpperBody));
assert(candidate.has("misty_blouse")&&candidate.has("casual_tank"));
const detailedHeads=new Set(Array.from({length:2000},()=>all.generate().items.Head));
assert(detailedHeads.has("female_head_young_detail")&&detailedHeads.has("female_head_middle_detail"));
assert(!a.list("Head").some(x=>x.id.endsWith("_detail")));
console.log("FEMALE_FACE_DETAIL_RANDOM_PASS heads="+detailedHeads.size);
const extraHair=new Set(Array.from({length:2000},()=>all.generate().items.Hair));
assert(extraHair.has("female_hair_corpo_bun")&&extraHair.has("female_hair_dual_braids"));
assert(!a.list("Hair").some(x=>x.id.startsWith("female_hair_")));
console.log("FEMALE_HAIR_DETAIL_RANDOM_PASS hair="+extraHair.size);
const cross=new Set();
for(let i=0;i<3000;i++){
 const x=all.generate();
 if(x.layers.inner){
  const pair=Catalog.upperBundles.find(y=>y.model===x.slots.UpperBody);
  assert(pair&&pair.inner===x.layers.inner&&pair.outer===x.layers.outer);
  assert(pair.coverage.hiddenRawBody);
  if(pair.candidate){assert(x.candidate);cross.add(pair.model);}
 }
}
assert.equal(cross.size,0);
const rejected=Catalog.upperBundles.filter(x=>x.collision?.status==="intersection_detected");
assert.equal(rejected.length,9);
for(const x of rejected){assert(x.collision.intersectionPairs>0);for(const m of x.bodyMasks){assert.equal(m.hidden+m.visible,m.triangles);assert.equal(m.maskHex.length,Math.ceil(m.triangles/8)*2);}}
const maleRig="male_base_deformation_driven";
assert.throws(()=>new Wardrobe({rig:maleRig}),RangeError);
const male=new Wardrobe({rig:maleRig,includeCandidates:true});
const shirts=new Set(),hair=new Set(),heads=new Set(),maleLooks=new Set();
for(let i=0;i<2000;i++){
 const x=male.generate();heads.add(x.items.Head);maleLooks.add(x.id);assert(x.candidate);hair.add(x.items.Hair);if(x.items.Hair)assert.equal(x.slots.Hair,items.get(x.items.Hair).model);else assert(!x.slots.Hair);
 assert(x.graph.endsWith("wardrobe_locomotion.nagraph.xml"));
 for(const id of Object.values(x.items))if(id)assert.equal(items.get(id).rig,maleRig);
 shirts.add(x.items.UpperBody);
}
assert.equal(shirts.size,5);
assert.deepEqual(heads,new Set(["male_coverage_head","male_head_young","male_head_older"]));
assert.deepEqual(hair,new Set([null,"male_pompadour","male_scavenger","cp77_male_midlength_wavy","cp77_male_messy_bob","cp77_male_afrohawk","cp77_male_mohawk",...["black_carbon","brown_medium","ginger_copper"].flatMap(p=>["male_pompadour_"+p,"male_scavenger_"+p])]));
assert(maleLooks.size>54);
console.log("MALE_DIVERSITY_PASS heads="+heads.size+" hair="+(hair.size-1)+" looks="+maleLooks.size);
console.log("LAYER_PASS cross="+cross.size+" male_shirts="+shirts.size);
console.log("WARDROBE_RANDOM_PASS draws=10000 distinct="+distinct.size+" items_seen="+seen.size+" candidate_items=2");
