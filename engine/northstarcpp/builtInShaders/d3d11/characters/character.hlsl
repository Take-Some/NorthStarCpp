
cbuffer Camera : register(b0) { row_major float4x4 view_projection; }
cbuffer Material : register(b1) { float alpha_cutoff; }
Texture2D albedo : register(t0);
SamplerState material_sampler : register(s0);
struct Vertex {float3 position : POSITION; float3 normal : NORMAL; float2 uv : TEXCOORD0;};
struct Pixel {float4 position : SV_Position; float3 normal : NORMAL; float2 uv : TEXCOORD0;};
Pixel character_vs(Vertex v) {
    Pixel p;
    p.position = mul(float4(v.position, 1), view_projection);
    p.normal = v.normal;
    p.uv = v.uv;
    return p;
}
float4 character_ps(Pixel p) : SV_Target {
    float4 color = albedo.Sample(material_sampler,p.uv);
    clip(color.a - alpha_cutoff);
    float lighting = 0.44 + 0.56 * saturate(dot(normalize(p.normal),
        normalize(float3(-0.45,0.8,-0.3))));
    float3 lit = saturate(color.rgb * lighting);
    return float4(lerp(lit*12.92, 1.055*pow(lit,1.0/2.4)-0.055,step(0.0031308,lit)),1);
}
