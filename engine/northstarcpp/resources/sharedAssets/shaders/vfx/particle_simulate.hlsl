// NorthStar GPU Particle Simulation — D3D12.
// All buffers are owned by engine.render; no gameplay or physics ownership.
// 64 threads/group. Compiled as cs_5_0: cs_simulate, cs_emit, cs_finalize.
struct Particle {
    float4 position_age;
    float4 velocity_life;
    float4 visual;
    uint4 metadata;
};
struct Emitter {
    float4 position_rate;
    float4 velocity_spread;
    float4 lifetime_size;
    uint4 metadata;
};
cbuffer ParticleFrame : register(b0) {
    float4 ns_time_wind;
    float4 ns_camera_ground;
    uint4 ns_counts_flags;
    float4 ns_collision_soft;
    row_major float4x4 ns_view_projection;
};
StructuredBuffer<Particle> ns_input : register(t0);
StructuredBuffer<Emitter> ns_emitters : register(t1);
Texture2D<float> ns_scene_depth : register(t2);
RWStructuredBuffer<Particle> ns_output : register(u0);
// Byte offsets: live 0, dead 4, overflow 8, reserved 12.
RWByteAddressBuffer ns_counters : register(u1);
RWByteAddressBuffer ns_draw_args : register(u2);
RWStructuredBuffer<uint> ns_dead_indices : register(u3);

uint ns_hash(uint x) {
    x^=x>>16; x*=0x7feb352du; x^=x>>15;
    x*=0x846ca68bu; x^=x>>16;return x;
}
float ns_unit(uint n){return float(ns_hash(n)&65535u)/65535.0;}
void ns_append(Particle p) {
    uint slot;
    ns_counters.InterlockedAdd(0,1u,slot);
    if(slot<ns_counts_flags.y)ns_output[slot]=p;
    else {uint ignored;ns_counters.InterlockedAdd(8,1u,ignored);}
}
bool ns_depth_hit(float3 world) {
#ifdef NS_GPU_DISABLE_DEPTH
    return false;
#else
    if((ns_counts_flags.w&2u)==0u)return false;
    float4 clip=mul(float4(world,1.0),ns_view_projection);
    if(clip.w<=0.0001)return false;
    float3 ndc=clip.xyz/clip.w;
    float2 uv=float2(.5+.5*ndc.x,.5-.5*ndc.y);
    if(any(uv<0.0)||any(uv>=1.0)||ndc.z<0.0||ndc.z>=1.0)return false;
    uint w,h;ns_scene_depth.GetDimensions(w,h);
    uint2 pos=uint2(uv*float2(w,h));
    float z=ns_scene_depth.Load(int3(pos,0));
    return z>0.0 && z<1.0 && ndc.z>z+ns_collision_soft.x;
#endif
}
[numthreads(64,1,1)]
void cs_simulate(uint3 gid:SV_DispatchThreadID) {
    uint index=gid.x;
    if(index>=ns_counts_flags.x || index>=ns_counts_flags.y)return;
    Particle p=ns_input[index];
    float dt=ns_time_wind.x;
    float new_age=p.position_age.w+dt;
    if(new_age>=p.velocity_life.w || p.velocity_life.w<=0.0){
        uint dead;ns_counters.InterlockedAdd(4,1u,dead);
        if(dead<ns_counts_flags.y)ns_dead_indices[dead]=index;
        return;
    }
    float damping=max(0.0,p.visual.y);
    float weight=damping>.0001?(1.0-exp(-damping*dt))/damping:dt;
    float attenuation=exp(-damping*dt);
    float gravity=max(0.0,p.visual.z);
    float gravity_step=damping>.0001?
        gravity*(dt-weight)/damping:.5*gravity*dt*dt;
    float phase=float(p.metadata.y&1023u)*.03125;
    float3 advection=float3(ns_time_wind.z,0.0,ns_time_wind.w);
    advection*=p.metadata.x==2u?.78:
               p.metadata.x==3u?.66:
               p.metadata.x==11u?.90:
               p.metadata.x==8u?.70:
               p.metadata.x==7u?.20:
               p.metadata.x==6u?.18:0.0;
    float t=p.position_age.w+dt*.5;
    float curl=p.visual.w;
    advection+=float3(curl*sin(t*3.1+phase),
                      curl*.25*sin(t*2.3+phase*1.7),
                      curl*cos(t*2.7+phase*1.3));
    p.position_age.xyz+=p.velocity_life.xyz*weight+advection*dt;
    p.position_age.y-=gravity_step;
    p.velocity_life.xyz*=attenuation;
    p.velocity_life.y-=gravity*weight;
    p.position_age.w=new_age;
    if((ns_counts_flags.w&1u)!=0u && p.position_age.y<=ns_camera_ground.w) {
        p.position_age.y=ns_camera_ground.w;
        p.velocity_life.y=abs(p.velocity_life.y)*saturate(ns_collision_soft.z);
        if(p.velocity_life.y<.08) p.velocity_life.y=0.0;
    }
    if(ns_depth_hit(p.position_age.xyz)){
        uint dead;ns_counters.InterlockedAdd(4,1u,dead);
        if(dead<ns_counts_flags.y)ns_dead_indices[dead]=index;
        return;
    }
    ns_append(p);
}
[numthreads(64,1,1)]
void cs_emit(uint3 gid:SV_DispatchThreadID) {
    if(gid.y>=ns_counts_flags.z)return;
    Emitter e=ns_emitters[gid.y];
    if(gid.x>=e.metadata.w)return;
    uint seed=ns_hash(e.metadata.y ^ (gid.x*0x9e3779b9u));
    float3 jitter=float3(ns_unit(seed+1u),ns_unit(seed+2u),
                         ns_unit(seed+3u))*2.0-1.0;
    Particle p;
    p.position_age=float4(e.position_rate.xyz,0.0);
    p.velocity_life.xyz=e.velocity_spread.xyz+jitter*e.velocity_spread.w;
    p.velocity_life.w=lerp(e.lifetime_size.x,e.lifetime_size.y,ns_unit(seed+4u));
    p.visual=float4(e.lifetime_size.z,.35,0.0,e.lifetime_size.w);
    p.metadata=uint4(e.metadata.x,seed,e.metadata.z,0u);
    ns_append(p);
}
[numthreads(1,1,1)]
void cs_finalize(uint3 gid:SV_DispatchThreadID) {
    if(any(gid!=0u))return;
    uint count=min(ns_counters.Load(0),ns_counts_flags.y);
    // D3D12_DRAW_ARGUMENTS and VkDrawIndirectCommand are both 16 bytes.
    // Six quad vertices, one instance per compacted particle.
    ns_draw_args.Store(0,6u);
    ns_draw_args.Store(4,count);
    ns_draw_args.Store(8,0u);
    ns_draw_args.Store(12,0u);
}
