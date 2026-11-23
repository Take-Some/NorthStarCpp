#version 450
#extension GL_GOOGLE_include_directive : require
layout(set=0,binding=0) uniform sampler2D sand_albedo;
layout(set=0,binding=1) uniform sampler2D sand_normal;
layout(set=0,binding=2) uniform sampler2D sand_roughness;
layout(set=0,binding=3) uniform sampler2D rock_albedo;
layout(set=0,binding=4) uniform sampler2D rock_normal;
layout(set=0,binding=5) uniform sampler2D rock_roughness;
layout(set=0,binding=6) uniform sampler2D forest_albedo;
layout(set=0,binding=7) uniform sampler2D forest_normal;
layout(set=0,binding=8) uniform sampler2D forest_roughness;
layout(location=0) in vec4 vertex_color;
layout(location=1) in vec3 vertex_world;
layout(location=2) flat in int vertex_surface;
layout(location=0) out vec4 output_color;
layout(push_constant) uniform ForwardAtmosphere {
    vec4 camera; // world metres + density
    vec4 haze;   // aerial scattering radiance
} atmosphere;
#ifdef NS_FORWARD_CSM
layout(set=1,binding=0,std140) uniform ForwardShadowMatrices {
    mat4 light_vp[3];
    vec4 splits;
    vec4 sun_direction; // matches CsmUniform layout
    vec4 pcss_filter; // enabled, tan(angular radius), max texels, quality
    vec4 pcss_cascade_lod; // x: dynamic cascade sample budgets
} forward_shadow;
layout(set=1,binding=1) uniform sampler2DArray forward_shadow_map;
#include "shadow_pcss_filter.glsl"
float forward_shadow_visibility(vec3 world,vec3 normal) {
    vec3 sun=normalize(forward_shadow.sun_direction.xyz);
    float bias=mix(.00030,.00145,1.-clamp(dot(normal,sun),0.,1.));
    for(int cascade=0;cascade<3;++cascade) {
        vec4 clip=forward_shadow.light_vp[cascade]*vec4(world,1.);
        if(abs(clip.w)<1.e-6)continue;
        vec3 uvz=clip.xyz/clip.w;
        vec2 uv=uvz.xy*.5+.5;
        if(any(lessThan(uv,vec2(.002))) ||
           any(greaterThan(uv,vec2(.998))) ||
           uvz.z<0. || uvz.z>=1.)continue;
        return ns_shadow_pcss(forward_shadow_map,uv,cascade,uvz.z,bias,
                              forward_shadow.light_vp[cascade],
                              forward_shadow.pcss_filter,forward_shadow.pcss_cascade_lod.x);
    }
    return 1.;
}
#endif
vec3 resolve_forward_haze(vec3 rgb,vec3 world) {
    if(atmosphere.camera.w<=0.)return rgb;
    float distance=length(world-atmosphere.camera.xyz);
    float h0=exp(clamp(-.025*atmosphere.camera.y,-8.,8.));
    float h1=exp(clamp(-.025*world.y,-8.,8.));
    float tau=min(20.,atmosphere.camera.w*distance*
                  clamp(.5*(h0+h1),.01,8.));
    float extinction=min(.96,1.-exp(-tau));
    return mix(rgb,atmosphere.haze.rgb,extinction);
}


vec3 triplanar_albedo(vec3 weights,vec3 pos,int kind) {
    vec2 yz=pos.yz*.65;
    vec2 xz=pos.xz*.65;
    vec2 xy=pos.xy*.65;
    vec3 a,b,c;
    if(kind==1) {
        a=texture(sand_albedo,yz).rgb;
        b=texture(sand_albedo,xz).rgb;
        c=texture(sand_albedo,xy).rgb;
    }else if(kind==2) {
        a=texture(rock_albedo,yz).rgb;
        b=texture(rock_albedo,xz).rgb;
        c=texture(rock_albedo,xy).rgb;
    }else {
        a=texture(forest_albedo,yz).rgb;
        b=texture(forest_albedo,xz).rgb;
        c=texture(forest_albedo,xy).rgb;
    }
    return a*weights.x+b*weights.y+c*weights.z;
}
vec3 triplanar_normal(vec3 weights,vec3 pos,int kind) {
    vec2 yz=pos.yz*.65;
    vec2 xz=pos.xz*.65;
    vec2 xy=pos.xy*.65;
    vec3 a,b,c;
    if(kind==1) {
        a=texture(sand_normal,yz).rgb;
        b=texture(sand_normal,xz).rgb;
        c=texture(sand_normal,xy).rgb;
    }else if(kind==2) {
        a=texture(rock_normal,yz).rgb;
        b=texture(rock_normal,xz).rgb;
        c=texture(rock_normal,xy).rgb;
    }else {
        a=texture(forest_normal,yz).rgb;
        b=texture(forest_normal,xz).rgb;
        c=texture(forest_normal,xy).rgb;
    }
    return a*weights.x+b*weights.y+c*weights.z;
}
float triplanar_rough(vec3 weights,vec3 pos,int kind) {
    vec2 yz=pos.yz*.65;
    vec2 xz=pos.xz*.65;
    vec2 xy=pos.xy*.65;
    float a,b,c;
    if(kind==1) {
        a=texture(sand_roughness,yz).r;
        b=texture(sand_roughness,xz).r;
        c=texture(sand_roughness,xy).r;
    }else if(kind==2) {
        a=texture(rock_roughness,yz).r;
        b=texture(rock_roughness,xz).r;
        c=texture(rock_roughness,xy).r;
    }else {
        a=texture(forest_roughness,yz).r;
        b=texture(forest_roughness,xz).r;
        c=texture(forest_roughness,xy).r;
    }
    return a*weights.x+b*weights.y+c*weights.z;
}
void main() {
    if(vertex_surface==0) {
        output_color=vec4(resolve_forward_haze(vertex_color.rgb,vertex_world),1.);
        return;
    }
    vec3 dx=dFdx(vertex_world),dy=dFdy(vertex_world);
    vec3 surface_normal=normalize(cross(dx,dy));
    if(surface_normal.y<0.)surface_normal=-surface_normal;
    vec3 weights=pow(abs(surface_normal),vec3(4.0));
    weights/=max(weights.x+weights.y+weights.z,.0001);
    vec3 albedo=triplanar_albedo(weights,vertex_world,vertex_surface);
    vec3 raw_normal=triplanar_normal(weights,vertex_world,vertex_surface);
    float roughness=triplanar_rough(weights,vertex_world,vertex_surface);
    vec2 tangent=raw_normal.rg*2.0-1.0;
    vec3 world_normal=normalize(surface_normal+vec3(tangent.x,0.0,tangent.y)*.18);
    vec3 sun=normalize(vec3(.45,.82,.35));
    float sun_visibility=1.;
#ifdef NS_FORWARD_CSM
    sun=normalize(forward_shadow.sun_direction.xyz);
    sun_visibility=forward_shadow_visibility(vertex_world,world_normal)*
                   forward_shadow.sun_direction.w;
#endif
    float light=.19+.95*max(dot(world_normal,sun),0.)*sun_visibility;
    float brightness=mix(.92,1.05,clamp(roughness,0.0,1.0));
    vec3 rgb=clamp(albedo*vertex_color.rgb*light*brightness,0.0,1.0);
    // The selected Vulkan swapchain format may be UNORM or sRGB.
    // Keep this shader in linear colors, consistent with attachment format.
    output_color=vec4(resolve_forward_haze(rgb,vertex_world),1.);
}
