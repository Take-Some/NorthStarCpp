// Public SDK -> engine.ui.documents -> typed NUI -> provider HTML/CSS path.
"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const api=path.join(__dirname,"..","engine","northstarcpp",
  "resources","sharedAssets","api");
const shared=path.join(__dirname,"..","engine","northstarcpp",
  "resources","sharedAssets");
const bootstrap=fs.readFileSync(path.join(api,"northstar","bootstrap.js"),"utf8");
const rootModule=fs.readFileSync(path.join(api,"ui","UI.js"),"utf8");
const first=bootstrap.indexOf("    class UI {");
const last=bootstrap.indexOf("    class Logger {",first);
assert(first>0 && last>first);
const documents=[],accessed=[];
const overrides=new Map();
const sandbox={
  engine:{ui:{
    documents:{
      apply:doc=>{documents.push(doc);return null;},
      readTextAsset:asset=>{
        accessed.push(asset);
        if(!/^ui\/[A-Za-z0-9_.\/-]+$/.test(asset))
          throw new Error("Unsafe VFS path");
        return overrides.has(asset)?overrides.get(asset):
          fs.readFileSync(path.join(shared,asset),"utf8");
      }
    },
    viewport:{viewportSize:()=>({width:640,height:410})}
  }},
  NorthStar:{modules:{engine:{}}}
};
const context=vm.createContext(sandbox);
const UI=vm.runInContext(bootstrap.slice(first,last)+"\nUI;",context);
sandbox.NorthStar.modules.engine.UI=UI;
vm.runInContext(rootModule,context,{filename:"scripts/ui/UI.js"});
const fragment="ui/cef_provider_demo.html";
const css="ui/cef_provider_demo.css";
const page=UI.loadHtmlAsset(fragment,{layer:"cefApp",css,captureInput:true});
assert.equal(page.mounted,false);
assert.equal(page.size,1);
page.mount();
assert.deepEqual(accessed,[fragment,css]);
const doc=documents.at(-1);
assert.equal(doc.target,"screen");
assert.equal(doc.nodes.length,1);
const element=doc.nodes[0];
assert.equal(element.id,"cefApp.htmlPanel");
assert.equal(element.type,"panel");
assert.match(element.props.html.value,/northstar-cef-shell/);
assert.match(element.props.stylesheet.value,/\.ns-action/);
assert.equal(element.props.width.value,640);
assert.equal(element.props.height.value,410);
assert.equal(element.props.capture_input.type,"bool");
assert.equal(element.props.capture_input.value,true);
// A CSS source edit uses the SAME logical root and typed engine.ui document.
page.set("htmlPanel",{stylesheet:":root { color: #efa900; }"});
assert.equal(documents.at(-1).nodes[0].props.stylesheet.value,
             ":root { color: #efa900; }");
assert.throws(()=>UI.loadHtmlAsset("../evil.html"),/trusted|VFS/i);
assert.throws(()=>UI.loadHtmlAsset("ui/../evil.html"),/trusted|VFS/i);
assert.throws(()=>UI.loadHtmlAsset("ui/cef_provider_demo.css"),/trusted|VFS/i);
assert.throws(()=>UI.loadHtmlAsset(fragment,{css:"ui/../styles.css"}),/trusted|VFS/i);
// Real asset reload keeps the same root and does not re-register handlers.
const originalPage=page;
overrides.set(css,"body { color: #efba46; }");
assert.equal(UI.reloadChangedHtmlAssets(),1);
assert.equal(page,originalPage);
assert.equal(documents.at(-1).nodes[0].props.stylesheet.value,
             "body { color: #efba46; }");
// Invalid HTML must not discard the last accepted UI document.
overrides.set(fragment,"");
const prior=documents.at(-1);
assert.equal(UI.reloadChangedHtmlAssets(),0);
assert.equal(documents.at(-1),prior);
overrides.set(fragment,"<div>Reloaded HUD</div>");
assert.equal(UI.reloadChangedHtmlAssets(),1);
assert.match(documents.at(-1).nodes[0].props.html.value,/Reloaded HUD/);
assert.equal(UI.resizeHtmlAssets({width:800,height:480}),1);
assert.equal(documents.at(-1).nodes[0].props.width.value,800);
assert.equal(documents.at(-1).nodes[0].props.height.value,480);
// Auto resizing is deliberately disabled for explicit-size HTML roots.
const hud=UI.loadHtmlAsset(fragment,{layer:"cefHud",
    width:320,height:180,responsive:false,captureInput:false});
hud.mount();
let hudNode=documents.at(-1).nodes.find(n=>n.id==="cefHud.htmlPanel");
assert.equal(hudNode.props.capture_input.value,false);
assert.equal(UI.resizeHtmlAssets({width:900,height:500}),1);
hudNode=documents.at(-1).nodes.find(n=>n.id==="cefHud.htmlPanel");
assert.equal(hudNode.props.width.value,320);
assert.equal(hudNode.props.height.value,180);
hud.dispose();
const shaded=UI.loadHtmlAsset(fragment,{layer:"cefShaderTest",css:false,
  captureInput:true,shaderSpirv:"ui/northstar_neon.frag.spv"});
shaded.mount();
assert.equal(documents.at(-1).nodes.find(n=>n.id==="cefShaderTest.htmlPanel").props.ui_shader_spirv.value,
             "ui/northstar_neon.frag.spv");
shaded.set("htmlPanel",{ui_shader_spirv:""});
assert.equal(documents.at(-1).nodes.find(n=>n.id==="cefShaderTest.htmlPanel").props.ui_shader_spirv.value,"");
shaded.dispose();
assert.throws(()=>UI.loadHtmlAsset(fragment,{css:false,
  shaderSpirv:"ui/../external.spv"}),/trusted|shader/i);
page.dispose();
assert.equal(documents.at(-1).nodes.length,0);
console.log("PASS HTML/CSS public SDK: trusted VFS source -> UIRoot -> engine.ui.documents.apply");
