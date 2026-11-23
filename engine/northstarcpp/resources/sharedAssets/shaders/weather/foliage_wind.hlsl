// Optional foliage vertex stage; apply only to explicitly authored foliage.
// Vertex input positions are already in world metres.
cbuffer FoliageFrame : register(b0) {
    row_major float4x4 ns_view_projection;
    float4 ns_wind;    // x/z m/s, elapsed time s, enabled (0/1)
    float4 ns_foliage; // root Y, crown height, stiffness, max bend metres
};
struct FoliageIn {
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float flex_mask : TEXCOORD1;
};
struct FoliageOut {
    float4 clip : SV_Position;
    float3 world : TEXCOORD1;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};
FoliageOut foliage_vs(FoliageIn input) {
    float3 p=input.position;
    const float speed=length(ns_wind.xy);
    if(ns_wind.w>.5 && speed>.0001) {
        float h=saturate((p.y-ns_foliage.x)/max(.0001,ns_foliage.y));
        float flex=saturate(input.flex_mask)*
                   (1.-saturate(ns_foliage.z))*h*h;
        float bend=min(ns_foliage.w,speed*.022*flex);
        float flutter=1.+.12*sin(ns_wind.z*.89+p.x*.27+p.z*.19);
        p.xz+=normalize(ns_wind.xy)*bend*flutter;
    }
    FoliageOut o;
    o.clip=mul(float4(p,1.),ns_view_projection);
    o.world=p;o.normal=input.normal;o.uv=input.uv;
    return o;
}
