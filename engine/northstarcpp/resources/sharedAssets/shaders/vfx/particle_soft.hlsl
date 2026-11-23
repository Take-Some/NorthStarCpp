// NorthStar VFX2 — optional D3D12 depth-aware soft particle billboard.
struct Particle {
 float4 position_age,velocity_life,visual;uint4 metadata;
};
cbuffer View : register(b0) {
 row_major float4x4 view_projection;
 float4 camera_right, camera_up;
 float4 clip_params; // near,far,softness,reversedZ flag
 float4 viewport; // width,height, unused,unused
};
StructuredBuffer<Particle> particles : register(t0);
Texture2D<float4> atlas : register(t1);
Texture2D<float> scene_depth : register(t2);
SamplerState bilinear_sampler : register(s0);
struct VertexOut {
 float4 position:SV_Position;
 float2 uv:TEXCOORD0;
 float4 tint:TEXCOORD1;
 float opacity:TEXCOORD2;
};
VertexOut vs_main(uint vertex_id:SV_VertexID,uint instance:SV_InstanceID){
 Particle p=particles[instance];
 float2 quad[6]={
   float2(-1.,1.),float2(-1.,-1.),float2(1.,1.),
   float2(1.,1.),float2(-1.,-1.),float2(1.,-1.)};
 float2 q=quad[vertex_id%6u];
 float size=max(.001,p.visual.x);
 float lifetime=max(.001,p.velocity_life.w);
 float fraction=saturate(p.position_age.w/lifetime);
 float scale=p.metadata.x==2u?lerp(.7,2.7,fraction):
             p.metadata.x==6u?lerp(1.,.6,fraction):1.;
 float3 world=p.position_age.xyz+
      camera_right.xyz*(q.x*size*.5*scale)+
      camera_up.xyz*(q.y*size*.5*scale);
 VertexOut result;
 result.position=mul(float4(world,1.),view_projection);
 result.uv=float2(q.x*.5+.5,.5-q.y*.5);
 result.opacity=saturate(1.-fraction)*min(1.,fraction*20.+.15);
 result.tint=p.metadata.x==6u?float4(1.,.57,.23,1.):
             p.metadata.x==1u?float4(1.,.78,.42,1.):
             p.metadata.x==7u?float4(.55,.75,1.,1.):
             float4(.71,.75,.79,1.);
 return result;
}
float linear_depth(float z){
 float near_z=max(.001,clip_params.x);
 float far_z=max(near_z+.1,clip_params.y);
 if(clip_params.w>.5)z=1.-z;
 return (near_z*far_z)/max(.00001,far_z-z*(far_z-near_z));
}
float4 ps_main(VertexOut input):SV_Target0 {
 float4 sample=atlas.Sample(bilinear_sampler,input.uv);
 float2 screen=input.position.xy/viewport.xy;
 float depth=scene_depth.SampleLevel(bilinear_sampler,screen,0.);
 float fade=depth>=1. && clip_params.w<.5?1.:
    saturate((linear_depth(depth)-linear_depth(input.position.z))/
             max(.01,clip_params.z));
 float alpha=saturate(sample.a*input.opacity*fade);
 // Straight alpha output. Pipeline must set SRC_ALPHA / INV_SRC_ALPHA.
 return float4(sample.rgb*input.tint.rgb,alpha);
}
