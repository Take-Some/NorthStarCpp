"use strict";
// Dedicated-server-only collision line-of-sight over 112 ORIGINAL static
// Unreal mesh colliders cooked as native NCM1. Does NOT implement Jolt,
// Unreal Chaos, brush CSG, navmesh or dynamic weapon capsule sweeps.
const fs=require("node:fs"),path=require("node:path"),crypto=require("node:crypto"),zlib=require("node:zlib");
const vsub=(a,b)=>[a[0]-b[0],a[1]-b[1],a[2]-b[2]];
const dot=(a,b)=>a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
const cross=(a,b)=>[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],
 a[0]*b[1]-a[1]*b[0]];
function segmentTriangle(a,b,v0,v1,v2){
 const d=vsub(b,a),e1=vsub(v1,v0),e2=vsub(v2,v0);
 const h=cross(d,e2),det=dot(e1,h);
 if(Math.abs(det)<1e-9)return false;
 const inv=1/det,s=vsub(a,v0),u=dot(s,h)*inv;
 if(u<0||u>1)return false;
 const q=cross(s,e1),v=dot(d,q)*inv;
 if(v<0||u+v>1)return false;
 const t=dot(e2,q)*inv;
 return t>1e-5&&t<1-1e-5;
}
function segmentBox(a,b,min,max){
 for(let tmin=0,tmax=1,axis=0;axis<3;axis++){
  const delta=b[axis]-a[axis];
  if(Math.abs(delta)<1e-10){
   if(a[axis]<min[axis]||a[axis]>max[axis])return false;
  }else{
   let enter=(min[axis]-a[axis])/delta;
   let leave=(max[axis]-a[axis])/delta;
   if(enter>leave)[enter,leave]=[leave,enter];
   tmin=Math.max(tmin,enter);tmax=Math.min(tmax,leave);
   if(tmin>tmax)return false;
  }
 }
 return true;
}
function localPoint(p,actor){
 let x=p[0]-actor.position[0],y=p[1]-actor.position[1],
  z=p[2]-actor.position[2];
 const [rx,ry,rz]=actor.rotation.map(deg=>deg*Math.PI/180);
 let c=Math.cos(-rz),s=Math.sin(-rz);
 [x,y]=[c*x-s*y,s*x+c*y];
 c=Math.cos(-ry);s=Math.sin(-ry);
 [x,z]=[c*x+s*z,-s*x+c*z];
 c=Math.cos(-rx);s=Math.sin(-rx);
 [y,z]=[c*y-s*z,s*y+c*z];
 return [x/actor.scale[0],y/actor.scale[1],z/actor.scale[2]];
}
function decodeNcm(buffer,sha){
 if(crypto.createHash("sha256").update(buffer).digest("hex")!==sha)
  throw new Error("Original NCM source triangle checksum changed");
 if(buffer.subarray(0,4).toString()!=="NCM1")throw new Error("NCM magic invalid");
 const nameLength=buffer.readUInt32LE(4),nv=buffer.readUInt32LE(8),
  ni=buffer.readUInt32LE(12),begin=16+nameLength;
 if(nameLength>256||!nv||nv>18000||ni%3||ni>54000||
    begin+nv*12+ni*4!==buffer.length)
  throw new Error("Original source NCM invalid length/count");
 const verts=[];
 const lower=[Infinity,Infinity,Infinity],upper=[-Infinity,-Infinity,-Infinity];
 for(let i=0;i<nv;i++){
  const pos=[buffer.readFloatLE(begin+i*12),
   buffer.readFloatLE(begin+i*12+4),buffer.readFloatLE(begin+i*12+8)];
  for(let k=0;k<3;k++){
   if(!Number.isFinite(pos[k]))throw new Error("NCM source vertex invalid");
   lower[k]=Math.min(lower[k],pos[k]);upper[k]=Math.max(upper[k],pos[k]);
  }
  verts.push(pos);
 }
 const indices=[];
 for(let i=0;i<ni;i++){
  const idx=buffer.readUInt32LE(begin+nv*12+i*4);
  if(idx>=nv)throw new Error("NCM index out of range");
  indices.push(idx);
 }
 return {verts,indices,lower,upper};
}
function loadWorld(assetsRoot,sceneManifest,collisionReport){
 const refs=collisionReport.source_collider_shapes;
 const original=sceneManifest.solid_mesh_colliders;
 if(!refs||!Array.isArray(original)||original.length!==112)
  throw new Error("Original 112 native solid source colliders unavailable");
 const byId=new Map(sceneManifest.native_mesh_entries.map(x=>[x.native_id,x]));
 const cached=new Map(),actors=[];
 for(const collider of original){
  const entry=byId.get(collider.id),spec=refs[collider.native_asset];
  if(!entry||!spec||!Array.isArray(entry.native_position)||
     !Array.isArray(entry.native_rotation)||
     !Array.isArray(entry.native_scale))throw new Error("Original collider actor transform missing");
  let model=cached.get(collider.native_asset);
  if(!model){
   const file=path.resolve(assetsRoot,spec.collision_file);
   if(!file.startsWith(path.resolve(assetsRoot)+path.sep))
    throw new Error("Unsafe source collider reference");
   model=decodeNcm(fs.readFileSync(file),spec.sha256);
   cached.set(collider.native_asset,model);
  }
  const actor={model,position:entry.native_position,rotation:entry.native_rotation,
   scale:entry.native_scale,sourceActor:collider.source_actor};
  if(actor.scale.some(s=>!Number.isFinite(s)||Math.abs(s)<1e-6))
   throw new Error("Invalid original collider scale");
  actors.push(actor);
 }
 const gridFile=path.resolve(assetsRoot,"..","migration","exports",
  "landscape","ActionRPG_P_Landscape_Collision_v2.json.gz");
 const grid=JSON.parse(zlib.gunzipSync(fs.readFileSync(gridFile)).toString("utf8"));
 if(grid.original_grid_quads!==63||grid.missing_samples?.length||
    grid.vertices_world_cm?.length!==4096)
  throw new Error("Source Unreal 64x64 Landscape heightfield unavailable");
 const q=63,transform=grid.source_transform;
 const [ox,oy]=transform.location_cm,[sx,sy]=transform.scale_cm;
 const yaw=transform.yaw_deg*Math.PI/180;
 function landscapeHeight(x,z){
  if(!Number.isFinite(x)||!Number.isFinite(z))throw new RangeError("Invalid ground query");
  const dx=x*100-ox,dy=-z*100-oy,c=Math.cos(yaw),s=Math.sin(yaw);
  const u=(c*dx+s*dy)/sx,v=(-s*dx+c*dy)/sy;
  if(u<0||v<0||u>q||v>q)return null;
  const i=Math.min(q-1,Math.trunc(u)),j=Math.min(q-1,Math.trunc(v));
  const a=u-i,b=v-j;
  const y=(ix,iz)=>grid.vertices_world_cm[iz*(q+1)+ix][2]/100;
  return (1-a)*(1-b)*y(i,j)+a*(1-b)*y(i+1,j)+
         (1-a)*b*y(i,j+1)+a*b*y(i+1,j+1);
 }
 function rayBlocked(from,to){
  const a=[from.x,from.y,from.z],b=[to.x,to.y,to.z];
  if(![...a,...b].every(Number.isFinite))
   throw new Error("Nonfinite server collision query");
  for(const actor of actors){
   const p=localPoint(a,actor),q=localPoint(b,actor),m=actor.model;
   if(!segmentBox(p,q,m.lower,m.upper))continue;
   const t=m.indices,v=m.verts;
   for(let i=0;i<t.length;i+=3){
    if(segmentTriangle(p,q,v[t[i]],v[t[i+1]],v[t[i+2]]))
     return {blocked:true,sourceActor:actor.sourceActor};
   }
  }
  return {blocked:false};
 }
 return Object.freeze({rayBlocked,landscapeHeight,
  originalLandscapeSamples:grid.vertices_world_cm.length,
  sourceSolidInstances:actors.length,
  originalSourceShapes:cached.size,sourceActorCollision:"NCM1 triangle meshes"});
}
module.exports={loadWorld,decodeNcm,segmentTriangle,segmentBox,localPoint};

