// D3D12 parity reference: same 48-byte std430-like structure and integrator.
// D3D12 CS pipeline and renderer integration are not wired in this phase.
struct ParticleState {
    float4 position_age;
    float4 velocity_drag;
    float4 params;
};
RWStructuredBuffer<ParticleState> Particles : register(u0);
cbuffer Step : register(b0) {float delta_seconds;uint particle_count;};
[numthreads(64,1,1)]
void main(uint3 dispatchThreadID:SV_DispatchThreadID) {
    uint index=dispatchThreadID.x;
    if(index>=particle_count)return;
    ParticleState p=Particles[index];
    if(p.position_age.w>=p.params.x||p.params.x<=0)return;
    float dt=min(delta_seconds,max(0,p.params.x-p.position_age.w));
    float damp=max(0,p.velocity_drag.w);
    float decay=exp(-damp*dt);
    float travel=damp>0.0001?(1-decay)/damp:dt;
    p.position_age.xyz+=p.velocity_drag.xyz*travel;
    p.position_age.y-=0.5*p.params.y*dt*dt;
    p.velocity_drag.xyz=float3(p.velocity_drag.x*decay,
        p.velocity_drag.y*decay-p.params.y*dt,
        p.velocity_drag.z*decay);
    p.position_age.w+=dt;
    Particles[index]=p;
}
