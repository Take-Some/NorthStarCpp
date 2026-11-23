// NorthStar GPU depth-collision compute stage (D3D12).
// Optional provider pipeline; same 48-byte particle state as Vulkan.
struct ParticleState {
    float4 position_age,velocity_drag,params;
};
RWStructuredBuffer<ParticleState> Particles:register(u0);
Texture2D<float> SceneDepth:register(t0);
cbuffer Collision:register(b0) {
    column_major float4x4 view_projection;
    column_major float4x4 inverse_view_projection;
    float4 options; // radius, restitution, depth tolerance, reverse Z
    float4 extent; // width,height,flip Y,enabled
};
float2 screen_uv(float2 ndc){
    float2 uv=ndc*.5+.5;
    if(extent.z>.5)uv.y=1.-uv.y;
    return uv;
}
float3 unproject(float2 uv,float depth){
    if(extent.z>.5)uv.y=1.-uv.y;
    float4 p=mul(inverse_view_projection,float4(uv*2.-1.,depth,1.));
    return p.xyz/max(abs(p.w),1e-6)*sign(p.w);
}
[numthreads(64,1,1)]
void main(uint3 tid:SV_DispatchThreadID){
    uint count,stride;
    Particles.GetDimensions(count,stride);
    uint id=tid.x;
    if(id>=count || extent.w<.5)return;
    ParticleState p=Particles[id];
    if(p.position_age.w>=p.params.x || p.params.x<=0.)return;
    if(dot(p.velocity_drag.xyz,p.velocity_drag.xyz)<.01)return;
    float4 projected=mul(view_projection,float4(p.position_age.xyz,1.));
    if(projected.w<=.001)return;
    float3 ndc=projected.xyz/projected.w;
    float2 uv=screen_uv(ndc.xy);
    if(any(uv<.002)||any(uv>.998)||ndc.z<0.||ndc.z>1.)return;
    uint w,h;SceneDepth.GetDimensions(w,h);
    int2 pixel=clamp(int2(uv*float2(w,h)),int2(1,1),int2(w-2,h-2));
    float z=SceneDepth.Load(int3(pixel,0));
    if(z<=.00001||z>=.99999)return;
    float behind=options.w>.5?(z-ndc.z):(ndc.z-z);
    if(behind<0.||behind>options.z)return;
    float2 center=(float2(pixel)+.5)/float2(w,h);
    float2 texel=1./float2(w,h);
    float zx=SceneDepth.Load(int3(pixel+int2(1,0),0));
    float zy=SceneDepth.Load(int3(pixel+int2(0,1),0));
    if(zx<=.00001||zx>=.99999||zy<=.00001||zy>=.99999)return;
    float3 hit=unproject(center,z);
    float3 along_x=unproject(center+float2(texel.x,0.),zx);
    float3 along_y=unproject(center+float2(0.,texel.y),zy);
    float3 triangle_normal=cross(along_x-hit,along_y-hit);
    if(dot(triangle_normal,triangle_normal)<1e-10)return;
    float3 normal=normalize(triangle_normal);
    if(dot(normal,p.velocity_drag.xyz)>0.)normal=-normal;
    if(length(hit-p.position_age.xyz)>.60)return;
    p.position_age.xyz=hit+normal*max(.005,options.x);
    p.velocity_drag.xyz=reflect(p.velocity_drag.xyz,normal)*
        clamp(options.y,0.,1.);
    Particles[id]=p;
}
