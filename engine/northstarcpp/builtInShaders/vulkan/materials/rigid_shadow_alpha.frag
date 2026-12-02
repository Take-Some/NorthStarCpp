#version 450
layout(set=1,binding=0) uniform sampler2D albedo_sampler;
layout(location=0) in vec2 shadow_uv;
layout(push_constant) uniform ShadowAlpha {
    layout(offset=4) uint material_flags;
    layout(offset=8) float alpha_cutoff;
    layout(offset=12) float tint_alpha;
} params;
void main() {
    // Match both alpha tests in material.frag, including its quantized
    // packed cutoff and the authored cutoff of a masked material variant.
    if((params.material_flags&(1u<<5u))!=0u) {
        float opacity=clamp(texture(albedo_sampler,shadow_uv).a*params.tint_alpha,0.,1.);
        float packed_cutoff=float((params.material_flags>>6u)&255u)/255.;
        if(opacity<max(params.alpha_cutoff,packed_cutoff))discard;
    }
}
