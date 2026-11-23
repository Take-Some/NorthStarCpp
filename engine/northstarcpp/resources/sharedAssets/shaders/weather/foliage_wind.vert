#version 450
// Optional foliage vertex stage, not a replacement for opaque material.vert.
// Foliage mask 0 leaves rigid roots untouched.
layout(location=0) in vec3 in_world;
layout(location=1) in vec3 in_normal;
layout(location=2) in vec2 in_uv;
layout(location=3) in float in_flex_mask;
layout(set=0,binding=0,std140) uniform FoliageFrame {
    mat4 view_projection;
    vec4 wind; // x/z m/s, time seconds, enable
    vec4 foliage; // root Y, crown height, stiffness, max bend metres
} ns;
layout(location=0) out vec3 out_world;
layout(location=1) out vec3 out_normal;
layout(location=2) out vec2 out_uv;
void main(){
    vec3 p=in_world;
    float speed=length(ns.wind.xy);
    if(ns.wind.w>.5 && speed>.0001){
        float h=clamp((p.y-ns.foliage.x)/max(.0001,ns.foliage.y),0.,1.);
        float flex=clamp(in_flex_mask,0.,1.)*
                   (1.-clamp(ns.foliage.z,0.,1.))*h*h;
        float bend=min(ns.foliage.w,speed*.022*flex);
        float flutter=1.+.12*sin(ns.wind.z*.89+p.x*.27+p.z*.19);
        p.xz+=normalize(ns.wind.xy)*bend*flutter;
    }
    out_world=p;
    out_normal=in_normal;
    out_uv=in_uv;
    gl_Position=ns.view_projection*vec4(p,1.);
}
