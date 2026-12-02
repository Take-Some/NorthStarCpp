
cbuffer Camera : register(b0) {row_major float4x4 vp;};
struct V {float3 pos:POSITION;float3 rgb:COLOR;};
struct P {float4 pos:SV_Position;float3 rgb:COLOR;float3 world:TEXCOORD0;};
P vs(V v){P p;p.pos=mul(float4(v.pos,1),vp);p.rgb=v.rgb;p.world=v.pos;return p;}
float4 ps(P p):SV_Target{return float4(p.rgb,1);}
struct GBufferOut {
    float4 albedo:SV_Target0;
    float4 normal_rough:SV_Target1;
    float4 emissive_metal:SV_Target2;
#if defined(NS_GBUFFER_V2)
    float4 auxiliary:SV_Target3;
#endif
};
GBufferOut ps_gbuffer(P p) {
    GBufferOut outp;
    float3 normal=cross(ddx(p.world),ddy(p.world));
    float length2=dot(normal,normal);
    normal=length2>1.e-10?normal*rsqrt(length2):float3(0,1,0);
    const bool luminous=max(p.rgb.r,max(p.rgb.g,p.rgb.b))>1.0001;
    outp.albedo=float4(luminous?float3(0,0,0):saturate(p.rgb),1);
    // Primitive vertices only provide a baked face tint, not PBR material
    // parameters. Negative signed roughness means unlit in both providers.
    outp.normal_rough=float4(normal,-0.7);
    outp.emissive_metal=float4(luminous?max(p.rgb,0.0):float3(0,0,0),0);
#if defined(NS_GBUFFER_V2)
    outp.auxiliary=float4(1,0,0,0);
#endif
    return outp;
}
