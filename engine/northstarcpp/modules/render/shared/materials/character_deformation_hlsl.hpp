#pragma once
// Generated from canonical builtInShaders sources.
namespace northstarcpp::shaders {
inline constexpr char character_deformation_compute[] = R"NSCHAR(// Dynamic palette reference compute pass. Source vertices are immutable.
// Provider integration (dispatch, barriers, draw-buffer consumption) is separate.
struct SkinInput {
    float4 position;
    float4 normal;
    uint4 joints0;
    uint4 joints1;
    float4 weights0;
    float4 weights1;
};
struct SkinOutput { float4 position; float4 normal; };
struct JointMatrix { float4 r0; float4 r1; float4 r2; float4 r3; };
StructuredBuffer<SkinInput> vertices : register(t0);
StructuredBuffer<JointMatrix> joints : register(t1);
RWStructuredBuffer<SkinOutput> deformed : register(u0);
cbuffer SkinDispatch : register(b0) { uint vertex_count; uint joint_count; uint2 padding; };
[numthreads(64,1,1)]
void cs_skin(uint3 id : SV_DispatchThreadID) {
    if(id.x >= vertex_count) return;
    SkinInput v=vertices[id.x];
    float3 p=0,n=0;
    float total=0;
    [unroll] for(uint group=0;group<2;group++) {
      [unroll] for(uint k=0;k<4;k++) {
        uint j=group==0?v.joints0[k]:v.joints1[k];
        float w=group==0?v.weights0[k]:v.weights1[k];
        if(w<=0 || j>=joint_count) continue;
        JointMatrix m=joints[j];
        p+=w*(v.position.x*m.r0.xyz+v.position.y*m.r1.xyz+v.position.z*m.r2.xyz+m.r3.xyz);
        n+=w*(v.normal.x*m.r0.xyz+v.normal.y*m.r1.xyz+v.normal.z*m.r2.xyz);
        total+=w;
      }
    }
    SkinOutput o;
    o.position=float4(total>1.e-6?p/max(total,1.e-6):v.position.xyz,1);
    o.normal=float4(dot(n,n)>1.e-12?n*rsqrt(max(dot(n,n),1.e-12)):v.normal.xyz,0);
    deformed[id.x]=o;
}
)NSCHAR";
inline constexpr char character_surface_corrective[] = R"NSCHAR(// Immutable garment topology, in-place disjoint edge batches.
// All stages operate on GPU buffers; no CPU geometry upload.
struct SkinOutput {float4 position;float4 normal;};
struct Edge {uint a,b;float rest;uint pad;};
StructuredBuffer<SkinOutput> skin : register(t0);
StructuredBuffer<uint2> groups : register(t1);
StructuredBuffer<uint> members : register(t2);
StructuredBuffer<Edge> edges : register(t3);
StructuredBuffer<uint> vertex_group : register(t4);
StructuredBuffer<uint2> adjacency : register(t5);
StructuredBuffer<uint> faces : register(t6);
StructuredBuffer<uint4> triangles : register(t7);
StructuredBuffer<SkinOutput> draw_vertices : register(t8);
RWStructuredBuffer<float4> anchors : register(u0);
globallycoherent RWStructuredBuffer<float4> points : register(u1);
RWStructuredBuffer<SkinOutput> corrected : register(u2);
cbuffer Settings : register(b0) {
 uint start,count,vertex_count,group_count;
 float max_offset,max_stretch;uint2 pad;
};
float3 bounded(float3 d){
 float l=length(d);
 return d*min(1.0,max_offset/max(l,1.e-12));
}
[numthreads(64,1,1)]
void cs_anchor(uint3 id:SV_DispatchThreadID){
 if(id.x>=group_count)return;
 uint2 g=groups[id.x];float3 p=0;
 for(uint k=0;k<g.y;k++)p+=skin[members[g.x+k]].position.xyz;
 p/=max(1,g.y);
 anchors[id.x]=float4(p,1);points[id.x]=float4(p,1);
}
void project_edge(uint index){
 Edge e=edges[index];float3 a=points[e.a].xyz,b=points[e.b].xyz;
 float3 d=b-a;float l=length(d),limit=e.rest*max_stretch;
 if(l<=limit||l<1.e-7)return;
 float3 step=d*((l-limit)*.42/l);
 float3 aa=anchors[e.a].xyz,ab=anchors[e.b].xyz;
 points[e.a]=float4(aa+bounded(a+step-aa),1);
 points[e.b]=float4(ab+bounded(b-step-ab),1);
}
[numthreads(64,1,1)]
void cs_project(uint3 id:SV_DispatchThreadID){
 if(id.x<count)project_edge(start+id.x);
}
// One workgroup owns the entire graph. Disjoint colored edge batches
// and uniform group barriers preserve the original solver ordering.
StructuredBuffer<uint2> color_ranges : register(t10);
[numthreads(256,1,1)]
void cs_project_fused(uint lane:SV_GroupIndex){
 for(uint iteration=0;iteration<start;iteration++){
  for(uint k=0;k<count;k++){
   uint2 range=color_ranges[iteration%2?count-1-k:k];
   for(uint e=lane;e<range.y;e+=256)project_edge(range.x+e);
   DeviceMemoryBarrierWithGroupSync();
  }
 }
}
// Optional persistent XPBD path. b0 pad.x selects cluster-offset transfer;
// b6 is used only by the resident cloth compute PSOs.
cbuffer ClothSettings : register(b6){
 float cloth_dt,cloth_compliance,cloth_gravity,cloth_damping;
 float cloth_follow;uint cloth_reset,cloth_members,cloth_triangles;
};
float cloth_mobility(uint i){return asfloat(members[cloth_members+i]);}
float3 cloth_bound(uint i,float3 p){
 float3 a=anchors[i].xyz,d=p-a;
 return a+d*min(1.,max_offset*cloth_mobility(i)/max(length(d),1.e-12));
}
[numthreads(64,1,1)]
void cs_cloth_integrate(uint3 id:SV_DispatchThreadID){
 uint i=id.x;if(i>=group_count)return;
 uint2 g=groups[i];float3 a=0;
 for(uint k=0;k<g.y;k++)a+=skin[members[g.x+k]].position.xyz;
 a/=float(g.y);
 float w=cloth_mobility(i);
 if((cloth_reset&1)!=0||w==0){
  anchors[i]=float4(a,1);points[i]=float4(a,1);points[group_count+i]=float4(a,1);return;
 }
 float3 shift=a-anchors[i].xyz;
 float3 x=points[i].xyz+shift,prev=points[group_count+i].xyz+shift;
 anchors[i]=float4(a,1);points[group_count+i]=float4(x,1);
 float3 next=x+(x-prev)*pow(cloth_damping,cloth_dt*60)+float3(0,-cloth_gravity*w*cloth_dt*cloth_dt,0);
 next=lerp(next,a,cloth_follow*(1-w*.46));
 points[i]=float4(cloth_bound(i,next),1);
}
void cloth_edge(uint i,uint iteration){
 Edge e=edges[i];float wa=cloth_mobility(e.a),wb=cloth_mobility(e.b);
 uint li=3*group_count+i;float lambda=iteration==0?0:points[li].x;
 float3 a=points[e.a].xyz,b=points[e.b].xyz,d=b-a;
 float l=length(d),target=length(anchors[e.b].xyz-anchors[e.a].xyz);
 float compliance=e.pad==1?max(cloth_compliance,2.e-5):cloth_compliance;
 float alpha=compliance/max(cloth_dt*cloth_dt,1.e-10);
 if(l<1.e-7||wa+wb<=0){points[li]=0;return;}
 float dl=(-(l-target)-alpha*lambda)/(wa+wb+alpha);
 points[li]=float4(lambda+dl,0,0,0);
 float3 n=d/l;
 points[e.a]=float4(cloth_bound(e.a,a-wa*dl*n),1);
 points[e.b]=float4(cloth_bound(e.b,b+wb*dl*n),1);
}
float3 position_at(uint i){
 float3 p=skin[i].position.xyz;uint g=vertex_group[i];
 if(g!=0xffffffff)p+=bounded(points[g].xyz-(pad.x!=0?anchors[g].xyz:p));
 return p;
}
// In the compute table t8 contains packed capsule records. The diagnostic
// vertex shader retains its original t8 interpretation.
float3 cloth_normal_or(float3 n,float3 fallback){float l=length(n);return l>1.e-6?n/l:fallback;}
float3 capsule_delta(float3 p,float3 a,float3 b){
 float3 axis=b-a;return p-(a+axis*saturate(dot(p-a,axis)/max(dot(axis,axis),1.e-12)));
}
float3 contact_project(uint i,float3 p){
 float3 anchor=anchors[i].xyz;
 if(cloth_mobility(i)==0)return anchor;
 for(uint c=0;c<((cloth_reset>>1)&31);++c){
  SkinOutput cap=draw_vertices[c];float4 a=cap.position,b=cap.normal;float r=a.w+b.w;
  float3 lower=min(a.xyz,b.xyz)-(r+max_offset),upper=max(a.xyz,b.xyz)+(r+max_offset);
  if(any(anchor<lower)||any(anchor>upper))continue;
  float3 base=capsule_delta(anchor,a.xyz,b.xyz),d=capsule_delta(p,a.xyz,b.xyz);
  float target=min(r,length(base)),l2=dot(d,d);
  if(l2<target*target){
   float3 n=l2>1.e-12?d*rsqrt(l2):cloth_normal_or(base,float3(0,1,0));
   p=cloth_bound(i,p+n*target-d);
  }
 }
 return p;
}
bool contact_valid(uint i){
 float3 anchor=anchors[i].xyz,p=points[i].xyz;
 for(uint c=0;c<((cloth_reset>>1)&31);++c){
  SkinOutput cap=draw_vertices[c];float4 a=cap.position,b=cap.normal;float r=a.w+b.w;
  float3 lower=min(a.xyz,b.xyz)-(r+max_offset),upper=max(a.xyz,b.xyz)+(r+max_offset);
  if(any(anchor<lower)||any(anchor>upper))continue;
  float target=min(r,length(capsule_delta(anchor,a.xyz,b.xyz)));
  if(length(capsule_delta(p,a.xyz,b.xyz))+.00005<target)return false;
 }
 return true;
}
static const float self_radius=.012;
groupshared uint self_heads[2048];
groupshared uint self_bad,self_verified;
uint self_hash(int3 c){
 uint3 u=asuint(c);return ((u.x*73856093u)^(u.y*19349663u)^(u.z*83492791u))&2047u;
}
int3 self_cell(float3 p){return int3(floor(p/(2.*self_radius)));}
void self_grid(uint lane){
 for(uint h=lane;h<2048;h+=256)self_heads[h]=0xffffffffu;
 GroupMemoryBarrierWithGroupSync();
 for(uint i=lane;i<group_count;i+=256){
  uint h=self_hash(self_cell(points[i].xyz)),next;
  InterlockedExchange(self_heads[h],i,next);
  points[i].w=next==0xffffffffu?-1.:float(next);
 }
 AllMemoryBarrierWithGroupSync();
}
float3 self_displacement(uint i,out bool conflict,bool query_only){
 float3 p=points[i].xyz,base=anchors[i].xyz,correction=0;
 int3 lower=self_cell(p-self_radius),upper=self_cell(p+self_radius);float wi=cloth_mobility(i);conflict=false;
 [loop] for(int z=lower.z;z<=upper.z;z++)[loop] for(int y=lower.y;y<=upper.y;y++)[loop] for(int x=lower.x;x<=upper.x;x++){
  int3 neighbor=int3(x,y,z);uint j=self_heads[self_hash(neighbor)];
  [loop] while(j!=0xffffffffu){
   float4 other=points[j];
   if(j!=i){
    float3 delta=p-other.xyz;float l2=dot(delta,delta);
    if(l2<self_radius*self_radius){
     float3 rest=base-anchors[j].xyz;float target=min(self_radius,length(rest)),l=sqrt(l2);
     if(l+.00005<target){
      conflict=true;if(query_only)return 0;float wj=cloth_mobility(j);
      if(wi+wj>0&&wi>0){
       float3 n=l>1.e-7?delta/l:cloth_normal_or(rest,float3(1,0,0));
       float3 step=n*((target-l)*wi/(wi+wj));
       if(dot(step,step)>dot(correction,correction))correction=step;
      }
     }
    }
   }
   j=other.w<0?0xffffffffu:uint(other.w);
  }
 }
 return correction;
}
void self_contact(uint lane){
 if(lane==0)self_verified=0;
 self_grid(lane);
 for(uint i=lane;i<group_count;i+=256){
  bool conflict;float3 d=self_displacement(i,conflict,false);
  points[2*group_count+i]=float4(contact_project(i,cloth_bound(i,points[i].xyz+d)),0);
 }
 AllMemoryBarrierWithGroupSync();
 for(uint i=lane;i<group_count;i+=256)points[i]=points[2*group_count+i];
 AllMemoryBarrierWithGroupSync();
 [loop] for(uint recovery=0;recovery<5;recovery++){
  self_grid(lane);
  if(lane==0)self_bad=0;
  GroupMemoryBarrierWithGroupSync();
  for(uint i=lane;i<group_count;i+=256){
   bool conflict=false;
   bool moved=any(points[i].xyz!=anchors[i].xyz);
   if(moved)self_displacement(i,conflict,true);
   bool bad=moved&&(conflict||!contact_valid(i));
   if(bad)InterlockedOr(self_bad,1);
   points[2*group_count+i]=float4(bad?anchors[i].xyz:points[i].xyz,bad?1.:0.);
  }
  AllMemoryBarrierWithGroupSync();
  if(self_bad==0){if(lane==0)self_verified=1;GroupMemoryBarrierWithGroupSync();return;}
  for(uint i=lane;i<group_count;i+=256){
   float4 p=points[2*group_count+i];points[i]=float4(p.xyz,1);
   if(p.w!=0)points[group_count+i]=float4(p.xyz,1);
  }
  AllMemoryBarrierWithGroupSync();
 }
 self_grid(lane);
}
groupshared uint cloth_invalid;
[numthreads(256,1,1)]
void cs_cloth_solve(uint lane:SV_GroupIndex){
 if((cloth_reset&1)!=0)return;
 for(uint iteration=0;iteration<start;iteration++)for(uint k=0;k<count;k++){
  uint2 r=color_ranges[iteration%2?count-1-k:k];
  for(uint e=lane;e<r.y;e+=256)cloth_edge(r.x+e,iteration);
  DeviceMemoryBarrierWithGroupSync();
 }
 if(((cloth_reset>>1)&31)!=0){
  for(uint i=lane;i<group_count;i+=256){
   points[i]=float4(contact_project(i,points[i].xyz),1);
   if(!contact_valid(i)){points[i]=anchors[i];points[group_count+i]=anchors[i];}
  }
  DeviceMemoryBarrierWithGroupSync();
 }
 if((cloth_reset&64)!=0)self_contact(lane);
 if(lane==0)cloth_invalid=0;
 GroupMemoryBarrierWithGroupSync();
 if(((cloth_reset>>1)&31)!=0)for(uint i=lane;i<group_count;i+=256)
  if(!contact_valid(i))InterlockedOr(cloth_invalid,1);
 if((cloth_reset&64)!=0&&self_verified==0)for(uint i=lane;i<group_count;i+=256){
  if(all(points[i].xyz==anchors[i].xyz))continue;
  bool conflict;self_displacement(i,conflict,true);if(conflict)InterlockedOr(cloth_invalid,1);
 }
 for(uint i=lane;i<cloth_triangles;i+=256){
  uint3 t=triangles[i].xyz;
  float3 a=cross(skin[t.y].position.xyz-skin[t.x].position.xyz,skin[t.z].position.xyz-skin[t.x].position.xyz);
  float3 b=cross(position_at(t.y)-position_at(t.x),position_at(t.z)-position_at(t.x));
  float area=dot(a,a);
  if(area>1.e-16&&(dot(a,b)<.20*area||any(isnan(b))||any(isinf(b))))InterlockedOr(cloth_invalid,1);
 }
 GroupMemoryBarrierWithGroupSync();
 if(cloth_invalid!=0)for(uint i=lane;i<group_count;i+=256){
  points[i]=anchors[i];points[group_count+i]=anchors[i];
 }
 DeviceMemoryBarrierWithGroupSync();
}
SkinOutput finalize_vertex(uint i){
 SkinOutput v=skin[i];float3 p=position_at(i);
 if(vertex_group[i]!=0xffffffff && length(p-v.position.xyz)>1.e-6){
  uint2 adj=adjacency[i];float3 delta=0;float area=0;
  for(uint k=0;k<adj.y;k++){
   uint3 t=triangles[faces[adj.x+k]].xyz;
   float3 a=cross(skin[t.y].position.xyz-skin[t.x].position.xyz,skin[t.z].position.xyz-skin[t.x].position.xyz);
   float3 b=cross(position_at(t.y)-position_at(t.x),position_at(t.z)-position_at(t.x));
   float la=length(a),lb=length(b);area+=la;
   if(la>=1.e-10&&lb>=1.e-10)delta+=(b/lb-a/la)*la;
  }
  if(area>1.e-10){float3 n=v.normal.xyz+delta/area;float l=length(n);if(l>1.e-6)v.normal=float4(n/l,0);}
 }
 v.position=float4(p,1);return v;
}
[numthreads(64,1,1)]
void cs_finalize(uint3 id:SV_DispatchThreadID){
 if(id.x<vertex_count)corrected[id.x]=finalize_vertex(id.x);
}

// Isolated diagnostic draw: directly consumes the compute output as SRV.
// A production material/shadow/G-buffer vertex path must consume the same data.

struct DrawOut {float4 position:SV_Position;float3 normal:NORMAL;};
DrawOut vs_corrected(uint id:SV_VertexID){
 SkinOutput v=draw_vertices[id];DrawOut o;
 o.position=float4(v.position.x*.86,(v.position.y-.95)*.86,.5+v.position.z*.2,1);
 o.normal=v.normal.xyz;return o;
}
float4 ps_corrected(DrawOut i):SV_Target{
 float3 n=normalize(i.normal);
 float l=.25+.75*abs(dot(n,normalize(float3(.3,.5,-1))));
 return float4(l*float3(.65,.76,.88),1);
}

// Production PBR vertex stage. Mesh-space correction is independent of world scale.
cbuffer CharacterCamera : register(b4) {row_major float4x4 view_projection;float4 camera_world;};
cbuffer CharacterWorld : register(b5) {row_major float4x4 mesh_world;};
StructuredBuffer<float2> character_uv : register(t9);
struct CharacterPbrOut {float4 clip:SV_Position;float3 world:TEXCOORD1;float3 normal:NORMAL;float2 uv:TEXCOORD0;};
CharacterPbrOut vs_character_material(uint id:SV_VertexID){
 SkinOutput v=draw_vertices[id];CharacterPbrOut o;
 float4 world=mul(float4(v.position.xyz,1),mesh_world);
 o.clip=mul(world,view_projection);o.world=world.xyz;
 o.normal=normalize(mul(v.normal.xyz,(float3x3)mesh_world));o.uv=character_uv[id];return o;
}

// Native material vertex layout (32 bytes), consumed by the existing
// D3D12 G-buffer and shadow input layouts. No camera-space baking.
struct MaterialVertex {float3 position;float3 normal;float2 uv;};
RWStructuredBuffer<MaterialVertex> material_vertices : register(u3);
[numthreads(64,1,1)]
void cs_finalize_material(uint3 id:SV_DispatchThreadID){
 uint i=id.x;if(i>=vertex_count)return;
 SkinOutput v=skin[i];if(group_count!=0)v=finalize_vertex(i);MaterialVertex o;
 o.position=mul(float4(v.position.xyz,1),mesh_world).xyz;
 o.normal=normalize(mul(v.normal.xyz,(float3x3)mesh_world));
 o.uv=character_uv[i];material_vertices[i]=o;
}
)NSCHAR";
}
