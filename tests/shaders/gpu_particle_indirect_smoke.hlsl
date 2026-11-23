// Compute-generated particle SSBO -> actual graphics indirect draw smoke.
struct Particle {float4 position_age,velocity_life,visual;uint4 metadata;};
StructuredBuffer<Particle> particles:register(t0);
struct VS {float4 clip:SV_Position;float4 color:COLOR0;};
VS vs_main(uint vertex:SV_VertexID,uint instance:SV_InstanceID){
 const float2 corners[6]={
  float2(-1,-1),float2(1,-1),float2(-1,1),
  float2(-1,1),float2(1,-1),float2(1,1)};
 Particle p=particles[instance];
 VS outv;
 outv.clip=float4(float2(p.position_age.x*.15,(p.position_age.y-2.)*.15)+
                   corners[vertex]*.11,.5,1.);
 outv.color=float4(1.,.2,.12,1.);
 return outv;
}
float4 ps_main(VS v):SV_Target0{return v.color;}
