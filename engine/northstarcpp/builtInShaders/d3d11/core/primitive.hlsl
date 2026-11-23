
cbuffer Camera : register(b0) { row_major float4x4 view_projection; };
struct Vertex {
    float3 position : POSITION;
    float3 color : COLOR;
    float surface : TEXCOORD1;
};
struct Pixel {
    float4 position : SV_Position;
    float3 color : COLOR;
    float3 world : TEXCOORD0;
    float surface : TEXCOORD1;
};
Texture2D sand_albedo : register(t1);
Texture2D sand_normal : register(t2);
Texture2D sand_roughness : register(t3);
Texture2D rock_albedo : register(t4);
Texture2D rock_normal : register(t5);
Texture2D rock_roughness : register(t6);
Texture2D forest_albedo : register(t7);
Texture2D forest_normal : register(t8);
Texture2D forest_roughness : register(t9);
SamplerState world_sampler : register(s0);
Pixel vertex_main(Vertex v) {
    Pixel p;
    p.position = mul(float4(v.position, 1.0), view_projection);
    p.color = v.color;
    p.world = v.position;
    p.surface = v.surface;
    return p;
}
float3 surface_triplanar(Texture2D tex,float3 world,float3 weights) {
    float3 yz=tex.Sample(world_sampler,world.yz * 0.16).rgb;
    float3 xz=tex.Sample(world_sampler,world.xz * 0.16).rgb;
    float3 xy=tex.Sample(world_sampler,world.xy * 0.16).rgb;
    return yz*weights.x+xz*weights.y+xy*weights.z;
}
float4 pixel_main(Pixel p) : SV_Target {
    if(p.surface<0.5)
        return float4(p.color,1.0);
    float3 normal=normalize(cross(ddy(p.world),ddx(p.world)));
    float3 weights=pow(abs(normal),4.0);
    weights/=max(dot(weights,1.0),0.0001);
    float3 albedo;
    float3 normalData;
    float roughness;
    if(p.surface<1.5) {
        albedo=surface_triplanar(sand_albedo,p.world,weights);
        normalData=surface_triplanar(sand_normal,p.world,weights);
        roughness=surface_triplanar(sand_roughness,p.world,weights).r;
    } else if(p.surface<2.5) {
        albedo=surface_triplanar(rock_albedo,p.world,weights);
        normalData=surface_triplanar(rock_normal,p.world,weights);
        roughness=surface_triplanar(rock_roughness,p.world,weights).r;
    } else {
        albedo=surface_triplanar(forest_albedo,p.world,weights);
        normalData=surface_triplanar(forest_normal,p.world,weights);
        roughness=surface_triplanar(forest_roughness,p.world,weights).r;
    }
    // Conservative terrain detail lighting, not a full PBR BRDF.
    float2 tangentNormal=normalData.rg*2.0-1.0;
    float3 worldNormal=normalize(normal + float3(tangentNormal.x,0.0,tangentNormal.y)*0.18);
    float lighting=0.56+0.36*saturate(dot(abs(worldNormal),
                                          normalize(float3(0.35,0.85,0.25))));
    float brightness=lerp(0.92,1.05,saturate(roughness));
    float3 litRgb=saturate(albedo*p.color*lighting*brightness);
    // The backbuffer is DXGI_FORMAT_R8G8B8A8_UNORM rather than SRGB.
    // sRGB BC1 samples are converted to linear by the GPU, so encode
    // the final lit material color before writing to the backbuffer.
    float3 encoded=lerp(litRgb*12.92,
        1.055*pow(litRgb,1.0/2.4)-0.055,step(0.0031308,litRgb));
    return float4(saturate(encoded),1.0);
}
