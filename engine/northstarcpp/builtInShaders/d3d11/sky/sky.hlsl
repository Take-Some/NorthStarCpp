
cbuffer Camera : register(b0) { row_major float4x4 view_projection; };
cbuffer SkyTint : register(b1) { float4 sky_tint; };
Texture2D sky_texture : register(t0);
SamplerState sky_sampler : register(s0);
struct SkyVertex { float3 position : POSITION; float2 uv : TEXCOORD0; };
struct SkyPixel { float4 position : SV_Position; float2 uv : TEXCOORD0; };
SkyPixel sky_vertex_main(SkyVertex v) {
    SkyPixel p;
    p.position = mul(float4(v.position * 100.0, 1.0), view_projection);
    // Sky UVs are not a photographic cloud map; the Perlin map is volumetric noise.
    p.uv = v.uv;
    return p;
}
float4 sky_pixel_main(SkyPixel p) : SV_Target {
    // engine.sky composites the authored HDR/cloud projection/flow maps
    // into one equirectangular RGBA8 source BEFORE the provider call.
    // Sampling it directly keeps Vulkan and D3D12 on the same data path.
    const float2 uv=float2(frac(p.uv.x),saturate(p.uv.y));
    float3 source=sky_texture.Sample(sky_sampler,uv).rgb;
    return float4(saturate(source*sky_tint.rgb),1.0);
}
