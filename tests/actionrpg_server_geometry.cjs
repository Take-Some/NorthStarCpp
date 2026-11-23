"use strict";
const fs=require("node:fs"),path=require("node:path"),assert=require("node:assert/strict");
const {loadWorld,decodeNcm,segmentTriangle}=require("../tools/actionrpg_server_geometry.cjs");
const root=path.resolve(__dirname,"..","..","Projects","ActionRPG_NorthStar");
const A=path.join(root,"assets"),M=path.join(root,"migration");
const scene=JSON.parse(fs.readFileSync(path.join(M,"native_worlds/ActionRPG_P_NorthStar.json")));
const report=JSON.parse(fs.readFileSync(path.join(M,"native_collision_cook_report.json")));
let n=0;function check(label,fn){fn();console.log("PASS",label);n++;}
let world;
check("server validates 112 original collision instances and 14 used unique NCM meshes",()=>{
 world=loadWorld(A,scene,report);
 assert.equal(world.sourceSolidInstances,112);
 assert.equal(world.originalSourceShapes,14);
});
check("source triangle in local space obstructs segment, clear segment is not blocked",()=>{
 const a=[0,0,-1],b=[0,0,1],v0=[-1,-1,0],
 v1=[1,-1,0],v2=[0,1,0];
 assert.equal(segmentTriangle(a,b,v0,v1,v2),true);
 assert.equal(segmentTriangle([10,0,-1],[10,0,1],v0,v1,v2),false);
});
check("source NCM1 asset checksum verified, mutation rejected",()=>{
 const spec=report.source_collider_shapes[scene.solid_mesh_colliders[0].native_asset];
 const file=path.join(A,spec.collision_file);
 const buf=fs.readFileSync(file);
 const source=decodeNcm(buf,spec.sha256);
 assert.ok(source.indices.length>=3);
 const corrupted=Buffer.from(buf);corrupted[corrupted.length-1]^=0x01;
 assert.throws(()=>decodeNcm(corrupted,spec.sha256),/checksum/);
});
check("world original triangle transforms into actual world ray interception",()=>{
 const item=scene.solid_mesh_colliders[0];
 const actor=scene.native_mesh_entries.find(e=>e.native_id===item.id);
 const shape=report.source_collider_shapes[item.native_asset];
 const obj=decodeNcm(fs.readFileSync(path.join(A,shape.collision_file)),shape.sha256);
 const v=obj.verts,idx=obj.indices;
 function transform(p){
  let [x,y,z]=p.map((q,i)=>q*actor.native_scale[i]);
  const [rx,ry,rz]=actor.native_rotation.map(deg=>deg*Math.PI/180);
  let c=Math.cos(rx),s=Math.sin(rx);[y,z]=[c*y-s*z,s*y+c*z];
  c=Math.cos(ry);s=Math.sin(ry);[x,z]=[c*x+s*z,-s*x+c*z];
  c=Math.cos(rz);s=Math.sin(rz);[x,y]=[c*x-s*y,s*x+c*y];
  const t=actor.native_position;return [x+t[0],y+t[1],z+t[2]];
 }
 function sub(a,b){return a.map((v,i)=>v-b[i]);}
 function cross(a,b){return [a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]];}
 let hit=false;
 for(let tri=0;tri<Math.min(idx.length,300);tri+=3){
  const [p,q,r]=[v[idx[tri]],v[idx[tri+1]],v[idx[tri+2]]].map(transform);
  let normal=cross(sub(q,p),sub(r,p));
  const length=Math.hypot(...normal);
  if(length<.0005)continue;
  normal=normal.map(v=>v/length);
  const mid=p.map((v,i)=>(v+q[i]+r[i])/3);
  const start=mid.map((v,i)=>v+normal[i]*.08);
  const end=mid.map((v,i)=>v-normal[i]*.08);
  hit=world.rayBlocked({x:start[0],y:start[1],z:start[2]},
    {x:end[0],y:end[1],z:end[2]}).blocked;
  if(hit)break;
 }
 assert.equal(hit,true,"Original world static source triangles must be raycastable");
});
check("world ray outside source-level bounds is clear",()=>{
 assert.equal(world.rayBlocked({x:99000,y:99000,z:99000},
  {x:99001,y:99000,z:99000}).blocked,false);
});
console.log("Original ActionRPG server native NCM collision:",n,"checks passed.");
