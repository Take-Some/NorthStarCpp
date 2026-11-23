"use strict";
const fs=require("node:fs"),path=require("node:path"),vm=require("node:vm");
const assert=require("node:assert/strict");
const project=path.resolve(__dirname,"..","..","Projects","ActionRPG_NorthStar","assets");
const read=file=>fs.readFileSync(path.join(project,file),"utf8");
let t=0;
function check(label,run){run();t++;console.log("PASS",label);}
function mock(provider="d3d12"){
 const calls={css:[],page:null,shader:null,disposed:false};
 const root={mount(){return this;},set(id,obj){
   assert.equal(id,"htmlPanel");assert.ok(typeof obj.stylesheet==="string");
   calls.css.push(obj.stylesheet);return this;},
   dispose(){calls.disposed=true;}};
 const UI={
   viewportSize:()=>({width:0,height:0}),
   loadHtmlAsset(asset,opts){
     assert.equal(asset,"ui/actionrpg_hud.html");
     assert.equal(opts.captureInput,false);
     assert.equal(opts.css,"ui/actionrpg_hud.css");
     assert.equal(opts.responsive,false);
     assert.equal(opts.width,1280);assert.equal(opts.height,720);
     calls.page=root;return root;
   },
   bindShaderMaterials(a,b,regions){
     assert.equal(a,root);assert.equal(b,"htmlPanel");
     calls.shader=regions;return {dispose(){}};
   }
 };
 const context={engine:{ui:{documents:{readTextAsset:()=>read("ui/actionrpg_hud.css")}}},
   API:{render:{provider:{name:()=>provider}}}};
 const vmContext=vm.createContext(context);
 vmContext.UI=UI;
 vm.runInContext(read("scripts/rpg_hud.js")+";this.HUD=ActionRPGHUD",vmContext);
 return {calls,Presenter:vmContext.HUD.Presenter,UI};
}
check("CEF interface uses actual assets and HTML5/CSS3 material regions",()=>{
 const x=mock("vulkan");const hud=new x.Presenter(x.UI).mount();
 assert.ok(x.calls.page);
 assert.equal(x.calls.shader.length,3);
 hud.dispose();assert.equal(x.calls.disposed,true);
});
check("CEF in D3D12 uses CSS shading and never captures gameplay input",()=>{
 const x=mock("d3d12");const hud=new x.Presenter(x.UI).mount();
 assert.equal(x.calls.shader,null);
 hud.update({health:160,maxHealth:1000,mana:40,maxMana:200,
  wave:"Wave_4",remaining:31.2,enemies:8,online:true});
 const css=x.calls.css.at(-1);
 assert.match(css,/--hp:0.16000/);
 assert.match(css,/--mana:0.20000/);
 assert.match(css,/--wave-label:"WAVE 4 \/ 5"/);
 assert.match(css,/SERVER AUTHORITATIVE/);
 assert.match(css,/backdrop-filter:blur/);
 assert.match(css,/@keyframes radarPulse/);
});
check("CEF HUD updates stylesheet without replacing DOM or HTML markup",()=>{
 const x=mock();const hud=new x.Presenter(x.UI).mount();
 const s={health:1000,maxHealth:1000,mana:100,maxMana:100,
  wave:"Wave_1",remaining:59,enemies:5,online:true};
 assert.equal(hud.update(s),true);
 assert.equal(hud.update(s),false);
 assert.equal(x.calls.css.length,1);
});
check("CEF HUD guards invalid numeric values and arbitrary wave names",()=>{
 const x=mock();const hud=new x.Presenter(x.UI).mount();
 hud.update({health:NaN,maxHealth:0,mana:-200,maxMana:0,
  wave:'";} #danger{opacity:1;',remaining:-4,enemies:NaN,online:false});
 const css=x.calls.css.at(-1);
 assert.match(css,/--hp:0.00000/);
 assert.match(css,/--mana:0.00000/);
 assert.match(css,/WAVE - \/ 5/);
 assert.doesNotMatch(css,/#danger/);
 assert.match(css,/OFFLINE PREVIEW/);
});
check("CEF HUD source HTML/CSS are separate valid project VFS resources",()=>{
 assert.match(read("ui/actionrpg_hud.html"),/id="hud-wave-card"/);
 assert.match(read("ui/actionrpg_hud.css"),/prefers-reduced-motion/);
});
console.log("ActionRPG CEF HTML/CSS GPU-ready HUD:",t,"checks passed.");
