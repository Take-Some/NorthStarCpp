// Generic engine UI compositor. No project-specific animation or art.
Texture2D image : register(t0);
SamplerState samplerLinear : register(s0);
cbuffer UiHoverFx : register(b0) {
    float4 fxRect;
    float4 fxMotion;
    float4 fxConfig;
};
struct Out { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; };
Out vs(uint id : SV_VertexID) {
    Out o;
    o.uv=float2((id<<1)&2,id&2);
    o.pos=float4(o.uv.x*2-1,1-o.uv.y*2,0,1);
    return o;
}
float4 ps(Out input) : SV_TARGET {
    if(fxConfig.z<=0.5) return image.Sample(samplerLinear,input.uv);
    float4 base=image.Sample(samplerLinear,float2(input.uv.x,input.uv.y*0.5));
    float4 overlay=image.Sample(samplerLinear,float2(input.uv.x,0.5+input.uv.y*0.5));
    return float4(saturate(overlay.rgb+base.rgb*(1-overlay.a)),
                  saturate(overlay.a+base.a*(1-overlay.a)));
}
