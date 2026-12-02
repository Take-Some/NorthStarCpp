#version 450
#extension GL_GOOGLE_include_directive : require
#ifndef NS_GRAPH_EXEC
#define NS_GRAPH_EXEC(p)
#endif
#ifndef NS_GRAPH_BASE
#define NS_GRAPH_BASE(p) vec4(1.0)
#endif
#ifndef NS_GRAPH_ROUGH
#define NS_GRAPH_ROUGH(p) vec4(factors.x)
#endif
#ifndef NS_GRAPH_METAL
#define NS_GRAPH_METAL(p) vec4(factors.y)
#endif
#ifndef NS_GRAPH_EMISSIVE
#define NS_GRAPH_EMISSIVE(p) vec4(0.0)
#endif
#ifndef NS_GRAPH_OPACITY
#define NS_GRAPH_OPACITY(p) vec4(1.0)
#endif
#ifndef NS_GRAPH_AO
#define NS_GRAPH_AO(p) vec4(1.0)
#endif
#ifndef NS_GRAPH_CLEARCOAT
#define NS_GRAPH_CLEARCOAT(p) vec4(0.0)
#endif
#ifndef NS_GRAPH_SHEEN
#define NS_GRAPH_SHEEN(p) vec4(0.0)
#endif
#ifndef NS_BLEND_MODE
#define NS_BLEND_MODE 0
#endif
#ifndef NS_ALPHA_CUTOFF
#define NS_ALPHA_CUTOFF 0.5
#endif
float saturate(float x){return clamp(x,0.0,1.0);}
vec2 saturate(vec2 x){return clamp(x,0.0,1.0);}
vec3 saturate(vec3 x){return clamp(x,0.0,1.0);}
vec4 saturate(vec4 x){return clamp(x,0.0,1.0);}
struct GraphInput {vec2 uv;};
layout(set=0,binding=0) uniform sampler2D albedo_sampler;
layout(set=0,binding=1) uniform sampler2D normal_sampler;
layout(set=0,binding=2) uniform sampler2D roughness_sampler;
layout(set=0,binding=3) uniform sampler2D metallic_sampler;
layout(set=0,binding=4) uniform sampler2D emissive_sampler;
struct GpuLight {
    vec4 position_range;
    vec4 color_intensity;
    vec4 direction_cone;
};
layout(set=0,binding=5,std430) readonly buffer DynamicLighting {
    vec4 source_count;
    GpuLight sources[];
} lighting;
// Engine Sky uses the provider-owned sky UBO already bound by
// Renderer::upload_material_textures() at set=0/binding=6.
// Match the full C ABI v4 sky uniform block, followed by cloud layers
// and celestial uniforms. Spatial weather arrays must precede the layers.
// The generated sharedAssets atmosphere.glsl is not standalone: every
// gpu_sky.atmo/clouds/sun_dir/flags reference requires this declaration.
layout(set=0,binding=6,std140) uniform NorthStarGpuSky {
    vec4 sun_dir;
    vec4 moon_dir;
    vec4 atmo;
    vec4 clouds;
    vec4 flags;
    vec4 camera_world;
    vec4 wind_world; // ABI v2 integrated wind X/Z km
    vec4 lightning_origin;
    vec4 spatial_meta;
    vec4 spatial_geometry[256];
    vec4 spatial_weather[256];
    vec4 lightning_sources[256];
    vec4 layer_geometry[3];
    vec4 layer_flow[3];
    vec4 celestial; // sine/cosine of latitude, sidereal angle, star density
    vec4 water_camera_angles; // cos/sin yaw, cos/sin pitch
    vec4 water_projection; // focal X/Y, near/far
    vec4 water_options; // quality, debug, temporal enabled, reserved
    vec4 water_previous_angles; // cos/sin yaw, cos/sin pitch
    vec4 water_previous_projection; // focal X/Y, near/far
    vec4 water_previous_camera; // xyz eye, reserved
    vec4 water_temporal; // history valid, maximum history weight, reserved
    vec4 terrain_repeat_m; // positive world metres per repeat, layers 0..3
} gpu_sky;
layout(set=0,binding=7) uniform sampler2D water_scene_sampler;
layout(set=0,binding=8) uniform sampler2D water_depth_sampler;
#ifdef NS_WATER_TEMPORAL
layout(set=0,binding=9) uniform sampler2D water_history_sampler;
layout(set=0,binding=10) uniform sampler2D water_history_hit_sampler;
#endif
layout(location=0) in vec2 vertex_uv;
layout(location=1) in vec3 vertex_normal;
layout(location=2) in vec4 vertex_tint;
layout(location=3) in vec4 vertex_params;
layout(location=4) in vec3 vertex_world;
layout(location=5) in vec3 vertex_eye_delta;
layout(location=0) out vec4 output_color;
#ifdef NS_WATER_TEMPORAL
layout(location=1) out vec4 output_water_reflection;
layout(location=2) out vec4 output_water_hit;
#endif
#ifdef NS_GBUFFER
layout(location=1) out vec4 output_normal_roughness;
layout(location=2) out vec4 output_emissive_metallic;
#ifdef NS_GBUFFER_V2
layout(location=3) out vec4 output_auxiliary; // AO, clearcoat, sheen, reserved
#endif
#endif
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
#ifdef NS_TERRAIN_SPLAT
vec4 ns_terrain_atlas(sampler2D tex,vec2 uv,vec2 du,vec2 dv,int layer) {
    vec2 size=vec2(textureSize(tex,0)),cell=size*.5,inner=cell-16.;
    vec2 tile=vec2(float(layer%2),float(layer/2))*cell;
    return textureGrad(tex,(tile+8.+fract(uv)*inner)/size,du*inner/size,dv*inner/size);
}
// Every chart uses the actual surface normal, so a neutral normal map stays
// neutral through a projection blend. Preserve each chart's UV handedness.
mat3 ns_terrain_chart(vec3 n,vec3 dx,vec3 dy,vec2 du,vec2 dv) {
    float det=du.x*dv.y-du.y*dv.x;
    if(abs(det)<1.e-10)return mat3(vec3(0),vec3(0),n);
    vec3 t=(dx*dv.y-dy*du.y)/det,b=(dy*du.x-dx*dv.x)/det;
    t-=n*dot(n,t);
    if(dot(t,t)<1.e-10)return mat3(vec3(0),vec3(0),n);
    t=normalize(t);
    b-=n*dot(n,b)+t*dot(t,b);
    if(dot(b,b)<1.e-10)return mat3(vec3(0),vec3(0),n);
    return mat3(t,normalize(b),n);
}
struct NsTerrainSurface {vec4 base;vec3 normal;vec2 rm;vec3 emissive;};
NsTerrainSurface ns_terrain_surface() {
    vec2 size=vec2(textureSize(metallic_sampler,0));
    vec2 mask_uv=(clamp(vertex_uv,0.,1.)*(size-1.)+.5)/size;
    vec4 w=max(texture(metallic_sampler,mask_uv),vec4(0));
    float total=dot(w,vec4(1));w=total>1.e-5?w/total:vec4(1,0,0,0);
    vec3 n=normalize(vertex_normal);
    vec3 dx=dFdx(vertex_world),dy=dFdy(vertex_world);
    // Keep the existing XZ chart on meadows. Steep faces gradually receive
    // world YZ/XY charts instead of stretching a top-down texture up a cliff.
    vec3 planes=pow(abs(n),vec3(4.));
    planes/=max(dot(planes,vec3(1)),1.e-8);
    planes=mix(vec3(0,1,0),planes,1.-smoothstep(.55,.85,abs(n.y)));
    planes*=step(vec3(.002),planes);
    planes/=max(dot(planes,vec3(1)),1.e-8);
    vec2 charts[3]=vec2[](vertex_world.zy,vertex_world.xz,vertex_world.xy);
    vec2 chart_dx[3]=vec2[](dx.zy,dx.xz,dx.xy);
    vec2 chart_dy[3]=vec2[](dy.zy,dy.xz,dy.xy);
    NsTerrainSurface s;
    s.base=vec4(0);s.normal=vec3(0);s.rm=vec2(0);s.emissive=vec3(0);
    for(int axis=0;axis<3;++axis) {
        // All screen derivatives above are evaluated before this branch.
        // textureGrad keeps mip selection valid at projection/splat edges.
        if(planes[axis]<=0.)continue;
        mat3 basis=ns_terrain_chart(n,dx,dy,chart_dx[axis],chart_dy[axis]);
        for(int i=0;i<4;++i) {
            float weight=planes[axis]*w[i],repeat_m=gpu_sky.terrain_repeat_m[i];
            vec2 uv=charts[axis]/repeat_m,du=chart_dx[axis]/repeat_m,dv=chart_dy[axis]/repeat_m;
            s.base+=weight*ns_terrain_atlas(albedo_sampler,uv,du,dv,i);
            s.normal+=weight*(basis*(ns_terrain_atlas(normal_sampler,uv,du,dv,i).xyz*2.-1.));
            s.rm+=weight*ns_terrain_atlas(roughness_sampler,uv,du,dv,i).rg;
            s.emissive+=weight*ns_terrain_atlas(emissive_sampler,uv,du,dv,i).rgb;
        }
    }
    s.normal=dot(s.normal,s.normal)>1.e-8?normalize(s.normal):n;
    return s;
}
#endif

// Character shading v1: local dielectric lobes; no screen-space diffusion.
vec3 ns_char_basis(vec3 n){
    return normalize(cross(abs(n.z)<.9?vec3(0,0,1):vec3(0,1,0),n));
}
vec3 ns_char_lobe(vec3 n,vec3 v,vec3 l,vec3 h,float r,float f0){
    float nv=max(.001,dot(n,v)),nl=max(.001,dot(n,l)),nh=saturate(dot(n,h));
    float vh=saturate(dot(v,h)),a=r*r,a2=a*a,d=nh*nh*(a2-1)+1;
    float k=(r+1)*(r+1)*.125;
    float g=(nv/(nv*(1-k)+k))*(nl/(nl*(1-k)+k));
    float f=f0+(1-f0)*pow(1-vh,5);
    return vec3(a2*g*f/max(3.14159265*d*d*4.*nv*nl,1.e-6));
}
vec3 ns_character_direct(vec3 base,vec3 n,vec3 v,vec3 l,float rough,float metal,
                           float code,vec3 diffuse,vec3 spec,float spec_scale){
    float nl=saturate(dot(n,l));
    int model=int(code*255.+.5);
    if(model==0||nl<=0)return (diffuse+spec)*nl;
    vec3 hv=l+v;
    if(dot(hv,hv)<1.e-10)return diffuse*nl;
    vec3 h=normalize(hv);
    if(model==1||model==3){
        // Local wrapped/tinted diffuse and two dielectric lobes. No backface
        // illumination, so the existing shadow receiver remains authoritative.
        vec3 spread=diffuse*nl*(1+vec3(.20,.10,.045)*(1-nl));
        vec3 gloss=.78*ns_char_lobe(n,v,l,h,max(.16,rough),.028)
                    +.22*ns_char_lobe(n,v,l,h,max(.10,rough*.52),.04);
        return spread+gloss*(nl*spec_scale);
    }
    if(model==2){
        vec3 gloss=.65*ns_char_lobe(n,v,l,h,max(.09,rough*.70),.025)
                    +.35*ns_char_lobe(n,v,l,h,max(.045,rough*.35),.025);
        return diffuse*nl+gloss*(nl*spec_scale);
    }
    if(model>=16){
        float phi=float(model-16)*3.14159265/239.;
        vec3 axis=ns_char_basis(n),other=cross(n,axis);
        vec3 t=axis*cos(phi)+other*sin(phi),b=cross(n,t);
        float ax=max(.035,rough*rough*.45),ay=max(.07,rough*rough*2.2);
        float nh=max(.001,dot(n,h)),nv=max(.001,dot(n,v));
        float x=dot(t,h)/ax,y=dot(b,h)/ay;
        float den=x*x+y*y+nh*nh;
        float D=1/max(3.14159265*ax*ay*den*den,1.e-6);
        float vl=length(vec2(ax*dot(t,v),ay*dot(b,v)))/nv;
        float ll=length(vec2(ax*dot(t,l),ay*dot(b,l)))/max(nl,.001);
        float G=2/(sqrt(1+vl*vl)+sqrt(1+ll*ll));
        float F=.04+.96*pow(1-saturate(dot(v,h)),5);
        return diffuse*nl+vec3(1,1,1)*(D*G*F/max(4*nv,.004))*spec_scale;
    }
    return (diffuse+spec)*nl;
}
float ns_character_code(vec3 n){
    int model=int(uint(vertex_params.w+.5)>>14u);
    if(model==4)return 3./255.;
    if(model==1||model==2)return float(model)/255.;
    if(model!=3)return 0.;
    vec2 du=dFdx(vertex_uv),dv=dFdy(vertex_uv);
    vec3 dx=dFdx(vertex_world),dy=dFdy(vertex_world);
    float det=du.x*dv.y-du.y*dv.x;
    vec3 axis=ns_char_basis(n),other=cross(n,axis),t=axis;
    if(abs(det)>1.e-10){
        vec3 U=(dx*dv.y-dy*du.y)/det;
        vec3 V=(dy*du.x-dx*dv.x)/det;
        vec2 flow=vec2(0,1);
        if((uint(vertex_params.w+.5)&8u)!=0u){
            vec2 rg=textureGrad(metallic_sampler,vertex_uv,du,dv).rg*2.-1.;
            if(dot(rg,rg)>.0025)flow=normalize(rg);
        }
        t=U*flow.x+V*flow.y;
        t-=n*dot(n,t);
        t=dot(t,t)>1.e-12?normalize(t):axis;
    }
    float phi=fract(atan(dot(t,other),dot(t,axis))/3.14159265);
    return (16.+floor(phi*239.+.5))/255.;
}

// Perspective and depth convention exactly match Vulkan FrameProjection.
float ns_water_linear_depth(float z) {
    float n=gpu_sky.water_projection.z, f=gpu_sky.water_projection.w;
    return n*f/max(f-z*(f-n),n);
}
bool ns_water_project(vec3 world,out vec2 uv,out float view_z) {
    vec4 a=gpu_sky.water_camera_angles;
    vec4 p=gpu_sky.water_projection;
    vec3 d=world-gpu_sky.camera_world.xyz;
    float h=d.x*a.x-d.z*a.y;
    float forward_z=d.x*a.y+d.z*a.x;
    float v=d.y*a.z-forward_z*a.w;
    view_z=d.y*a.w+forward_z*a.z;
    if(view_z<=p.z || view_z>=p.w)return false;
    uv=vec2(h*p.x,-v*p.y)/view_z*.5+.5;
    return all(greaterThan(uv,vec2(.001))) &&
           all(lessThan(uv,vec2(.999)));
}
float ns_water_depth_at(vec2 uv) {
    ivec2 size=textureSize(water_depth_sampler,0);
    return texelFetch(water_depth_sampler,
                      clamp(ivec2(uv*vec2(size)),ivec2(0),size-1),0).r;
}
// Match radiance filtering to the nearest depth sample used by the SSR hit.
// Ordinary bilinear filtering leaks bright sky through masked leaf edges.
bool ns_water_reflection_radiance(vec2 uv,out vec3 radiance,out float coverage) {
    radiance=vec3(0.);
    coverage=0.;
    ivec2 size=textureSize(water_depth_sampler,0);
    if(any(lessThanEqual(size,ivec2(0))) ||
       any(notEqual(size,textureSize(water_scene_sampler,0))) ||
       any(isnan(uv)) || any(isinf(uv)) ||
       any(lessThan(uv,vec2(0.))) || any(greaterThan(uv,vec2(1.))))return false;
    ivec2 anchor=clamp(ivec2(uv*vec2(size)),ivec2(0),size-1);
    float anchor_depth=texelFetch(water_depth_sampler,anchor,0).r;
    vec3 anchor_color=texelFetch(water_scene_sampler,anchor,0).rgb;
    if(isnan(anchor_depth) || isinf(anchor_depth) ||
       anchor_depth<0. || anchor_depth>=.999999 ||
       any(isnan(anchor_color)) || any(isinf(anchor_color)))return false;
    float hit_z=ns_water_linear_depth(anchor_depth);
    if(isnan(hit_z) || isinf(hit_z) || hit_z<=0.)return false;
    // Keep a finite nearest-anchor fallback; never borrow another surface
    // when the filtered footprint has no valid support.
    radiance=clamp(anchor_color,vec3(0.),vec3(65000.));
    float pixel_metres=2.*hit_z/
        max(gpu_sky.water_projection.y*float(size.y),1.);
    if(isnan(pixel_metres) || isinf(pixel_metres) || pixel_metres<=0.)return true;
    float depth_tolerance=clamp(pixel_metres*2.,.08,1.5);
    vec2 pixel=uv*vec2(size)-.5;
    ivec2 base=ivec2(floor(pixel));
    vec2 fraction=fract(pixel);
    vec3 sum=vec3(0.);
    float support=0.;
    for(int y=0;y<2;++y)for(int x=0;x<2;++x) {
        ivec2 tap=base+ivec2(x,y);
        if(any(lessThan(tap,ivec2(0))) || any(greaterThanEqual(tap,size)))continue;
        float raw=texelFetch(water_depth_sampler,tap,0).r;
        if(isnan(raw) || isinf(raw) || raw<0. || raw>=.999999)continue;
        float tap_z=ns_water_linear_depth(raw);
        if(isnan(tap_z) || isinf(tap_z) || abs(tap_z-hit_z)>depth_tolerance)continue;
        vec3 color=texelFetch(water_scene_sampler,tap,0).rgb;
        if(any(isnan(color)) || any(isinf(color)))continue;
        float weight=(x==0?1.-fraction.x:fraction.x)*
                     (y==0?1.-fraction.y:fraction.y);
        sum+=clamp(color,vec3(0.),vec3(65000.))*weight;
        support+=weight;
    }
    if(support>1.e-5 && !any(isnan(sum)) && !any(isinf(sum))) {
        radiance=clamp(sum/support,vec3(0.),vec3(65000.));
        // Renormalization preserves the hit's radiance, not its footprint.
        // Let unsupported sky/depth taps fall back to the environment blend.
        coverage=clamp(support,0.,1.);
    }
    return true;
}
// Reconstruct view-space distance in metres from a perspective depth sample.
// The framebuffer uses a positive-height Vulkan viewport (Y down).
vec3 ns_water_unproject(vec2 uv,float depth) {
    vec4 a=gpu_sky.water_camera_angles;
    vec4 p=gpu_sky.water_projection;
    float z=ns_water_linear_depth(depth);
    vec2 ndc=uv*2.-1.;
    float h=ndc.x*z/p.x, v=-ndc.y*z/p.y;
    float forward_z=z*a.z-v*a.w;
    float dy=v*a.z+z*a.w;
    return gpu_sky.camera_world.xyz+
           vec3(h*a.x+forward_z*a.y,dy,-h*a.y+forward_z*a.x);
}
// A valid background point must be behind the water surface, not above it.
bool ns_water_bottom(vec2 uv,float surface_y,out vec3 bottom) {
    float depth=ns_water_depth_at(uv);
    bottom=vec3(0.);
    if(depth>=.9999)return false;
    bottom=ns_water_unproject(uv,depth);
    return bottom.y<=surface_y+.002;
}
float ns_water_fresnel(float cos_i) {
    const float eta=1./1.333;
    float c=clamp(cos_i,0.,1.);
    float ct=sqrt(max(0.,1.-eta*eta*(1.-c*c)));
    float rs=(eta*c-ct)/max(eta*c+ct,1.e-5);
    float rp=(c-eta*ct)/max(c+eta*ct,1.e-5);
    return .5*(rs*rs+rp*rp);
}
// World-space ray march with linear depth and binary hit refinement.
float ns_water_ssr(vec3 origin,vec3 direction,out vec2 hit_uv) {
    hit_uv=vec2(0.);
    int quality=int(gpu_sky.water_options.x+.5);
    if(quality==0 || direction.y<=.001)return 0.;
    int steps=quality==1?24:(quality==2?48:72);
    const int refine_steps=7;
    float max_t=min(800.,gpu_sky.water_projection.w);
    float t=.15, previous_t=0.;
    bool previous_front=false;
    for(int i=0;i<steps && t<max_t;++i) {
        vec2 uv;float ray_z;
        if(!ns_water_project(origin+direction*t,uv,ray_z))break;
        float raw=ns_water_depth_at(uv);
        float scene_z=ns_water_linear_depth(raw);
        float delta=ray_z-scene_z;
        if(raw<.999999 && delta>=0. && previous_front) {
            float lo=previous_t,hi=t;
            vec2 refined_uv=uv;float refined_z=ray_z;
            for(int j=0;j<refine_steps;++j) {
                float mid=(lo+hi)*.5;
                vec2 mid_uv;float mid_z;
                if(!ns_water_project(origin+direction*mid,mid_uv,mid_z))return 0.;
                float mid_raw=ns_water_depth_at(mid_uv);
                if(mid_raw>=.999999 || mid_z<ns_water_linear_depth(mid_raw))lo=mid;
                else {hi=mid;refined_uv=mid_uv;refined_z=mid_z;}
            }
            float hit_depth=ns_water_depth_at(refined_uv);
            float error=refined_z-ns_water_linear_depth(hit_depth);
            float tolerance=clamp(refined_z*.0025,.08,1.5);
            if(hit_depth<.999999 && error>=0. && error<tolerance) {
                hit_uv=refined_uv;
                vec2 edge=min(hit_uv,1.-hit_uv);
                // Rays nearly parallel to the water plane have unstable
                // screen-space support. Fade into the existing cutoff.
                return smoothstep(.001,.05,direction.y)*
                       smoothstep(.002,.045,min(edge.x,edge.y))*
                       (1.-smoothstep(max_t*.75,max_t,hi))*
                       (1.-smoothstep(tolerance*.5,tolerance,error));
            }
        }
        previous_front=(raw>=.999999 || delta<0.);
        previous_t=t;
        t+=.18+t*(quality==1?.35:(quality==2?.18:.115));
    }
    return 0.;
}

#ifdef NS_WATER_TEMPORAL
bool ns_water_finite(vec3 v) {
    return !any(isnan(v)) && !any(isinf(v));
}
bool ns_water_previous_project(vec3 world,out vec2 uv,out float view_z) {
    vec4 a=gpu_sky.water_previous_angles;
    vec4 p=gpu_sky.water_previous_projection;
    vec3 d=world-gpu_sky.water_previous_camera.xyz;
    float h=d.x*a.x-d.z*a.y;
    float forward_z=d.x*a.y+d.z*a.x;
    float v=d.y*a.z-forward_z*a.w;
    view_z=d.y*a.w+forward_z*a.z;
    uv=vec2(0.);
    if(isnan(view_z) || isinf(view_z) || view_z<=p.z || view_z>=p.w ||
       p.x<=0. || p.y<=0.)return false;
    uv=vec2(h*p.x,-v*p.y)/view_z*.5+.5;
    return all(greaterThan(uv,vec2(0.))) &&
           all(lessThan(uv,vec2(1.)));
}

// Reproject the reflected image, not the opaque hit or a stationary water
// pixel. Hit/plane validation rejects parallax errors from the moving waves.
vec3 ns_water_temporal_reflection(vec3 current,vec3 hit_world,vec2 hit_uv,
                                 vec3 water_normal,vec2 screen_uv,
                                 float confidence,out float history_weight) {
    history_weight=0.;
    if(!(gpu_sky.water_options.z>=.5) || !(gpu_sky.water_temporal.x>=.5) ||
       !(gpu_sky.water_temporal.y>0.) || isinf(gpu_sky.water_temporal.y) ||
       !(confidence>0.))return current;
    if(!ns_water_finite(hit_world) || !ns_water_finite(current) ||
       !ns_water_finite(water_normal))return current;

    float plane_distance=dot(hit_world-vertex_world,water_normal);
    if(plane_distance<=.005 ||
       gpu_sky.water_previous_camera.y<=vertex_world.y+.005)return current;
    vec3 virtual_hit=hit_world-2.*plane_distance*water_normal;
    vec2 previous_uv,current_virtual_uv;
    float previous_z,current_virtual_z;
    if(!ns_water_previous_project(virtual_hit,previous_uv,previous_z) ||
       !ns_water_project(virtual_hit,current_virtual_uv,current_virtual_z))return current;

    ivec2 size=textureSize(water_history_sampler,0);
    if(any(notEqual(size,textureSize(water_scene_sampler,0))) ||
       any(notEqual(size,textureSize(water_history_hit_sampler,0))))return current;
    // Apply virtual-hit velocity to this water pixel. This cancels small
    // current-frame SSR depth/refinement errors in the mirror projection.
    vec2 velocity=previous_uv-current_virtual_uv;
    previous_uv=screen_uv+velocity;
    if(any(lessThanEqual(previous_uv,vec2(0.))) ||
       any(greaterThanEqual(previous_uv,vec2(1.))))return current;
    float hit_z=ns_water_linear_depth(ns_water_depth_at(hit_uv));
    float pixel_metres=2.*max(hit_z,current_virtual_z)/
        max(gpu_sky.water_projection.y*float(size.y),1.);
    float hit_tolerance=clamp(pixel_metres*2.5,.12,2.);
    vec2 pixel=previous_uv*vec2(size)-.5;
    ivec2 base=ivec2(floor(pixel));
    vec2 fraction=fract(pixel);
    vec3 history=vec3(0.);
    float support=0.,old_confidence=0.;
    // Hardware bilinear filtering would blend valid water with cleared or
    // unrelated history. Validate each tap before reconstructing the sample.
    for(int y=0;y<2;++y)for(int x=0;x<2;++x) {
        ivec2 tap=base+ivec2(x,y);
        if(any(lessThan(tap,ivec2(0))) || any(greaterThanEqual(tap,size)))continue;
        vec4 old=texelFetch(water_history_sampler,tap,0);
        vec4 metadata=texelFetch(water_history_hit_sampler,tap,0);
        if(any(isnan(old)) || any(isinf(old)) ||
           any(isnan(metadata)) || any(isinf(metadata)) || old.a<=.001 ||
           abs(metadata.w-vertex_world.y)>.025)continue;
        float error=length(metadata.xyz-hit_world);
        if(error>=hit_tolerance)continue;
        float weight=(x==0?1.-fraction.x:fraction.x)*
                     (y==0?1.-fraction.y:fraction.y)*
                     (1.-smoothstep(hit_tolerance*.5,hit_tolerance,error));
        history+=max(old.rgb,vec3(0.))*weight;
        old_confidence+=clamp(old.a,0.,1.)*weight;
        support+=weight;
    }
    if(support<.25)return current;
    history/=support;
    old_confidence/=support;

    // Bound old radiance by the current reflected object. Exclude depth
    // discontinuities so bright sky behind a tree cannot widen the clamp.
    vec3 lower=current,upper=current;
    ivec2 hit_pixel=ivec2(hit_uv*vec2(size));
    float depth_tolerance=max(.10,pixel_metres*4.);
    for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x) {
        ivec2 tap=hit_pixel+ivec2(x,y);
        if(any(lessThan(tap,ivec2(0))) || any(greaterThanEqual(tap,size)))continue;
        float raw=texelFetch(water_depth_sampler,tap,0).r;
        if(isnan(raw) || isinf(raw) || raw<0. || raw>=.999999 ||
           abs(ns_water_linear_depth(raw)-hit_z)>depth_tolerance)continue;
        vec3 radiance=texelFetch(water_scene_sampler,tap,0).rgb;
        if(!ns_water_finite(radiance))continue;
        lower=min(lower,radiance);
        upper=max(upper,radiance);
    }
    vec3 margin=(upper-lower)*.05+vec3(.003);
    history=clamp(history,max(vec3(0.),lower-margin),upper+margin);
    float motion_pixels=length(velocity*vec2(size));
    float motion_weight=1./(1.+motion_pixels*.08);
    history_weight=clamp(gpu_sky.water_temporal.y,0.,.95)*
        sqrt(clamp(confidence*old_confidence,0.,1.))*
        smoothstep(.25,.75,support)*motion_weight;
    return mix(current,history,history_weight);
}
#endif

const float PI=3.14159265;
void main() {
#ifdef NS_WATER_TEMPORAL
    // Cleared validity also prevents non-water materials populating history.
    output_water_reflection=vec4(0.);
    output_water_hit=vec4(0.);
#endif
#ifdef NS_GPU_SKY
    // collect_material_vertices() emits a fullscreen quad and places the
    // interpolated world-space viewing ray into vertex_world. Render the
    // actual shared-assets atmosphere/cloud functions, not an unlit
    // material placeholder. Both output formats use the same UBO.
    vec4 sky_color=ns_render_gpu_sky(normalize(vertex_world),vertex_tint);
#ifdef NS_GBUFFER
    output_color=vec4(sky_color.rgb,1.0);
    output_normal_roughness=vec4(0.0,1.0,0.0,-0.7);
    output_emissive_metallic=vec4(0.0);
#ifdef NS_GBUFFER_V2
    output_auxiliary=vec4(1.0,0.0,0.0,0.0);
#endif
#else
    output_color=sky_color;
#endif
    return;
#endif
    GraphInput p;p.uv=vertex_uv;
    vec4 base_color=vertex_tint;
    vec4 factors=vec4(vertex_params.y,vertex_params.x,vertex_params.z,0.0);
    uvec4 present=uvec4(uint(vertex_params.w+0.5),0u,0u,0u);
    NS_GRAPH_EXEC(p)
#ifdef NS_TERRAIN_SPLAT
    NsTerrainSurface terrain=ns_terrain_surface();
    vec4 base=terrain.base;float opacity=1.;
#else
    vec4 base=texture(albedo_sampler,vertex_uv)*vertex_tint*NS_GRAPH_BASE(p);
    float opacity=saturate(base.a*saturate((NS_GRAPH_OPACITY(p)).x));
#endif
    if((present.x&(1u<<5u))!=0u) {
        float cutoff=float((present.x>>6u)&255u)/255.0;
        if(opacity<cutoff)discard;
    }
#if NS_BLEND_MODE == 1
    if(opacity < NS_ALPHA_CUTOFF) discard;
#endif
    if(vertex_params.z>.5) {
#ifdef NS_GBUFFER
        output_color=vec4(base.rgb,1);
        output_normal_roughness=vec4(normalize(vertex_normal),-.7);
        output_emissive_metallic=vec4(
            texture(emissive_sampler,vertex_uv).rgb+NS_GRAPH_EMISSIVE(p).rgb,0);
#ifdef NS_GBUFFER_V2
        output_auxiliary=vec4(1.0,0.0,0.0,0.0);
#endif
#else
        output_color=vec4(base.rgb+texture(emissive_sampler,vertex_uv).rgb+
                          NS_GRAPH_EMISSIVE(p).rgb,opacity);
#endif
        return;
    }
#ifdef NS_TERRAIN_SPLAT
    float metallic=clamp(terrain.rm.y,0.,1.);
    float roughness=clamp(terrain.rm.x,.055,1.);
    vec3 N=terrain.normal;
    vec3 material_emissive=terrain.emissive;
#else
    float metallic=clamp((NS_GRAPH_METAL(p)).x*
                          texture(metallic_sampler,vertex_uv).r,0.0,1.0);
    float roughness=clamp((NS_GRAPH_ROUGH(p)).x*
                           texture(roughness_sampler,vertex_uv).r,0.055,1.0);
    vec3 N=normalize(vertex_normal);
#if defined(NS_GRAPH_NORMAL)
    bool useBump=true; // authored tangent-space normal overrides texture
#else
    bool useBump=(present.x & 2u)!=0u;
#endif
    if(useBump) {
        vec3 dx=dFdx(vertex_world),dy=dFdy(vertex_world);
        vec2 duv=dFdx(vertex_uv),dvv=dFdy(vertex_uv);
        float determinant=duv.x*dvv.y-duv.y*dvv.x;
        if(abs(determinant)>1e-6) {
            vec3 T=normalize((dx*dvv.y-dy*duv.y)/determinant);
            T=normalize(T-N*dot(T,N));
            vec3 B=normalize(cross(N,T));
#if defined(NS_GRAPH_NORMAL)
            vec3 normalSample=(NS_GRAPH_NORMAL(p)).xyz*2.0-1.0;
#else
            vec3 normalSample=texture(normal_sampler,vertex_uv).xyz*2.0-1.0;
#endif
            if(dot(normalSample,normalSample)>1e-8)
                N=normalize(mat3(T,B,N)*normalSample);
        }
    }
    vec3 material_emissive=texture(emissive_sampler,vertex_uv).rgb+NS_GRAPH_EMISSIVE(p).rgb;
if((present.x&(1u<<17u))!=0u) {
    int foliage_light_count=clamp(int(lighting.source_count.x),0,lighting.sources.length());
    for(int light_index=0;light_index<foliage_light_count;++light_index) {
        GpuLight leaf_light=lighting.sources[light_index];
        float kind=leaf_light.direction_cone.w;
        if(kind<=-1.5 && kind>-2.5 &&
           leaf_light.color_intensity.r>=leaf_light.color_intensity.b) {
            vec3 leaf_direction=normalize(-leaf_light.direction_cone.xyz);
            float transmission=pow(max(dot(-N,leaf_direction),0.0),2.0);
            material_emissive+=base.rgb*leaf_light.color_intensity.rgb*
                (leaf_light.color_intensity.w*transmission*.075);
        }
    }
}
#endif
#ifdef NS_GBUFFER
    output_color=vec4(base.rgb,1);
    output_normal_roughness=vec4(N,roughness);
    output_emissive_metallic=vec4(material_emissive,metallic);
#ifdef NS_GBUFFER_V2
    // Match D3D12: extended PBR channels are actual material values,
    // not permanently the neutral (1,0,0,0) GBuffer clear color.
    output_auxiliary=vec4(
        clamp((NS_GRAPH_AO(p)).x,0.0,1.0),
        clamp((NS_GRAPH_CLEARCOAT(p)).x,0.0,1.0),
        clamp((NS_GRAPH_SHEEN(p)).x,0.0,1.0),ns_character_code(N));
#endif
    return;
#endif
    uint material_model=uint(vertex_params.w+.5)>>14u;
    if(material_model==6u) {
        vec3 view_delta=gpu_sky.camera_world.xyz-vertex_world;
        float view_length=length(view_delta);
        vec3 V=view_length>1.e-4?view_delta/view_length:vec3(0.,1.,0.);
        float time=gpu_sky.clouds.z;
        vec2 p=vertex_world.xz;
        float wind_speed=max(0.,gpu_sky.wind_world.z);
        vec2 wind_input=gpu_sky.wind_world.xy;
        vec2 wind=length(wind_input)>.001?normalize(wind_input):normalize(vec2(.82,.57));
        vec2 d1=normalize(wind+vec2(.21,-.13));
        vec2 d2=normalize(wind+vec2(-.37,.28));
        vec2 d3=vec2(-wind.y,wind.x);
        // Keep a calm alpine surface reflective; broaden the spectrum with wind.
        float wave_scale=mix(.12,1.,smoothstep(.2,12.,wind_speed));
        float f1=dot(p,d1)*1.15+time*1.35;
        float f2=dot(p,d2)*2.35-time*.92;
        float f3=dot(p,d3)*4.4+time*2.1;
        vec2 gradient=wave_scale*(.075*cos(f1)*d1*1.15+
                            .032*cos(f2)*d2*2.35+.012*cos(f3)*d3*4.4);
        // Suppress sub-pixel wave frequencies to reduce distant shimmer.
        float pixel_world=max(length(dFdx(vertex_world)),length(dFdy(vertex_world)));
        gradient*=1.-smoothstep(.15,1.5,pixel_world);
        vec3 waterN=normalize(vec3(-gradient.x,1.,-gradient.y));
        vec2 screen_size=vec2(textureSize(water_scene_sampler,0));
        vec2 screen_uv=clamp(gl_FragCoord.xy/screen_size,vec2(.001),vec2(.999));
        vec3 bottom;
        bool bottom_valid=ns_water_bottom(screen_uv,vertex_world.y,bottom);
        // UV.x is authored as min(depth_m/4,1); only use it as a bounded
        // fallback when the opaque depth buffer cannot supply the bottom.
        float fallback_depth=clamp(vertex_uv.x,0.,1.)*4.;
        float vertical_depth=bottom_valid?max(vertex_world.y-bottom.y,0.):fallback_depth;
        // Contact coverage is measured at this pixel before refraction moves
        // the bottom lookup. It affects only the first centimetres of water.
        float contact_depth=vertical_depth;
        vec3 T=refract(-V,waterN,1./1.333);
        float optical_length=clamp(vertical_depth/max(-T.y,.10),0.,80.);
        vec2 refract_uv=screen_uv;
        vec2 projected_uv;float projected_z;
        if(bottom_valid && T.y<-.01 &&
           ns_water_project(vertex_world+T*optical_length,projected_uv,projected_z)) {
            vec3 displaced_bottom;
            if(ns_water_bottom(projected_uv,vertex_world.y,displaced_bottom) &&
               abs(displaced_bottom.y-bottom.y)<max(.35,vertical_depth*.6)) {
                refract_uv=projected_uv;
                bottom=displaced_bottom;
                vertical_depth=max(vertex_world.y-bottom.y,0.);
                optical_length=clamp(length(bottom-vertex_world),0.,80.);
            }
        }
        // RGB extinction (m^-1): starting artistic freshwater coefficients.
        // Beer-Lambert transmission plus a homogeneous single-scatter proxy.
        vec3 extinction=vec3(.48,.16,.085);
        vec3 transmittance=exp(-extinction*optical_length);
        float daylight=clamp(gpu_sky.atmo.x,0.,1.);
        vec3 inscatter=vec3(.018,.115,.145)*mix(.08,1.,daylight);
        vec3 refracted=bottom_valid?textureLod(water_scene_sampler,refract_uv,0.).rgb:inscatter;
        // A bounded procedural caustic proxy at the sampled bottom point,
        // not an additional light projected onto arbitrary opaque geometry.
        if(bottom_valid) {
            vec2 q=bottom.xz*2.2;
            float ca=abs(sin(q.x+sin(q.y*1.7+time*.6)+time*.3));
            float cb=abs(sin(q.y*1.4+sin(q.x*.9-time*.4)));
            float caustic=pow(1.-min(ca,cb),10.)*.24*daylight*
                max(gpu_sky.sun_dir.y,0.)*exp(-vertical_depth*.85);
            refracted*=1.+caustic;
        }
        vec3 transmitted=refracted*transmittance+inscatter*(1.-transmittance);
        vec3 R=reflect(-V,waterN);
        float sky_horizon=smoothstep(-.22,.38,R.y);
        vec3 sky_reflection=mix(vec3(.045,.075,.09),vec3(.43,.62,.78),sky_horizon)*
                            mix(.08,1.,daylight);
        float sun_reflection=pow(max(dot(R,normalize(gpu_sky.sun_dir.xyz)),0.),384.)*
                            clamp(gpu_sky.atmo.z,0.,8.);
        sky_reflection+=vec3(1.,.83,.64)*sun_reflection*.16;
        vec2 reflection_uv;
        float ssr_confidence=ns_water_ssr(vertex_world+vec3(0.,.035,0.),R,reflection_uv);
        vec3 reflection=sky_reflection;
        float history_weight=0.;
        if(ssr_confidence>0.) {
            vec3 reflected_radiance;
            float radiance_coverage;
            if(!ns_water_reflection_radiance(reflection_uv,reflected_radiance,radiance_coverage))
                ssr_confidence=0.;
            else ssr_confidence*=radiance_coverage;
#ifdef NS_WATER_TEMPORAL
            vec3 hit_world=ns_water_unproject(reflection_uv,ns_water_depth_at(reflection_uv));
            if(ssr_confidence>0. && ns_water_finite(reflected_radiance) && ns_water_finite(hit_world)) {
                reflected_radiance=ns_water_temporal_reflection(
                    reflected_radiance,hit_world,reflection_uv,waterN,screen_uv,
                    ssr_confidence,history_weight);
                reflected_radiance=clamp(reflected_radiance,vec3(0.),vec3(65000.));
                output_water_reflection=vec4(reflected_radiance,ssr_confidence);
                // Metadata always describes this frame's hit, never a blend.
                output_water_hit=vec4(hit_world,vertex_world.y);
            } else {
                reflected_radiance=sky_reflection;
                ssr_confidence=0.;
            }
#endif
            reflection=mix(sky_reflection,reflected_radiance,ssr_confidence);
        }
        float fresnel=ns_water_fresnel(dot(waterN,V));
        vec3 color=mix(transmitted,reflection,fresnel);
        float shore=1.-smoothstep(.035,.35,vertical_depth);
        float foam_noise=sin(p.x*2.7+time*1.1)*sin(p.y*3.1-time*.83);
        float foam=shore*smoothstep(.35,.8,foam_noise)*mix(.12,.75,wave_scale);
        color=mix(color,vec3(.78,.86,.82)*mix(.08,1.,daylight),foam);
        if(bottom_valid && contact_depth<.08) {
            float coverage=smoothstep(.005,.08,contact_depth);
            vec3 bank=textureLod(water_scene_sampler,screen_uv,0.).rgb;
            color=mix(bank,color,coverage);
        }
        // Away from the contact band, the pre-water scene is already included
        // in transmitted radiance; alpha must not blend the background again.
        int debug=int(gpu_sky.water_options.y+.5);
        if(debug==1)color=mix(vec3(.35,.02,.02),vec3(.02,1.,.04),ssr_confidence);
        if(debug==2)color=bottom_valid?vec3(clamp(vertical_depth/8.,0.,1.)):vec3(1.,0.,1.);
        if(debug==3)color=transmittance;
        if(debug==4)color=ssr_confidence<=0.?vec3(.02,.08,.5):
            (history_weight>.001?vec3(.02,.3+.7*history_weight,.04):vec3(.7,.03,.02));
        output_color=vec4(max(color,vec3(0.)),1.);
        return;
    }
    vec3 V=normalize(vec3(0.0,0.0,1.0));
    if(int(uint(vertex_params.w+.5)>>14u)==5){
        V=normalize(vertex_eye_delta);
        float nv=dot(N,V);
        if(nv<.0001)discard;
        float F=.0204+.9796*pow(1.-saturate(nv),5.);
        vec3 L=normalize(vec3(.45,.82,.30)),h=L+V;
        float spec=dot(h,h)>1.e-10?ns_char_lobe(N,V,L,normalize(h),max(.09,roughness),.0204).x:0.;
        vec3 reflection=vec3(.32,.40,.50)+vec3(min(spec*saturate(dot(N,L))*2.,2.));
        output_color=vec4(reflection,saturate(F*opacity));return;
    }
    vec3 f0=mix(vec3(.04),base.rgb,metallic);
    float a=roughness*roughness;
    float a2=a*a;
    float k=(roughness+1.0)*(roughness+1.0)/8.0;
    float materialAo=clamp((NS_GRAPH_AO(p)).x,0.0,1.0);
    float materialClearcoat=clamp((NS_GRAPH_CLEARCOAT(p)).x,0.0,1.0);
    float materialSheen=clamp((NS_GRAPH_SHEEN(p)).x,0.0,1.0);
    float code=ns_character_code(N);
    vec3 rgb=base.rgb*(.13*materialAo);
    int count=clamp(int(lighting.source_count.x),0,lighting.sources.length());
    for(int i=0;i<max(count,1);++i) {
        vec3 L=normalize(vec3(.45,.82,.35));
        vec3 lightColor=vec3(2.1);
        if(count>0) {
            GpuLight light=lighting.sources[i];
            float kind=light.direction_cone.w;
            if(kind<=-2.5) {
                rgb+=base.rgb*light.color_intensity.rgb*light.color_intensity.w*materialAo;
                continue;
            }
            float attenuation=1.;
            if(kind<=-1.5) {
                L=normalize(-light.direction_cone.xyz);
            } else {
                vec3 towardLight=light.position_range.xyz-vertex_world;
                float distance=length(towardLight);
                if(distance>=light.position_range.w || distance<.0001)continue;
                L=towardLight/distance;
                float radial=clamp(1.0-distance/light.position_range.w,0.0,1.0);
                attenuation=radial*radial;
            }
            if(kind>=0.0) {
                vec3 direction=normalize(light.direction_cone.xyz);
                float angle=dot(direction,-L);
                attenuation*=smoothstep(light.direction_cone.w,
                                         min(1.0,light.direction_cone.w+.1),angle);
            }
            lightColor=light.color_intensity.rgb*
                (light.color_intensity.w*attenuation);
        }
        float ndl=max(dot(N,L),0.0);
        if(ndl<=.0)continue;
#ifdef NS_FORWARD_CSM
        // The engine.sky directional sun moves during the day. The sun's
        // warm tint distinguishes it from the cool moon; do not require a
        // dot-product match with the CSM's current fixed reference direction
        // or *all* real daylight frames silently bypass the shadow receiver.
        if(count==0 ||
           (count>0 && lighting.sources[i].direction_cone.w<=-1.5 &&
            lighting.sources[i].color_intensity.r>=
                lighting.sources[i].color_intensity.b))
            lightColor*=forward_shadow_visibility(vertex_world,N);
#endif
        vec3 H=normalize(L+V);
        float ndv=max(dot(N,V),.001);
        float ndh=max(dot(N,H),.001);
        float vdh=max(dot(V,H),0.0);
        float denom=(ndh*ndh*(a2-1.0)+1.0);
        float D=a2/(PI*denom*denom+1e-6);
        float G=(ndv/(ndv*(1.0-k)+k))*(ndl/(ndl*(1.0-k)+k));
        vec3 F=f0+(1.0-f0)*pow(1.0-vdh,5.0);
        vec3 spec=D*G*F/max(4.0*ndv*ndl,.001);
        vec3 diffuse=(vec3(1.0)-F)*(1.0-metallic)*base.rgb/PI;
        rgb+=ns_character_direct(base.rgb,N,V,L,roughness,metallic,code,diffuse,spec,1.)*lightColor;
    }
    float materialNoV=clamp(dot(N,V),0.0,1.0);
    float grazing=pow(1.0-materialNoV,5.0);
    rgb+=materialClearcoat*vec3(0.08)*grazing+
         materialSheen*base.rgb*0.06*grazing;
    rgb+=material_emissive;
    output_color=vec4(max(rgb,vec3(0.0)),opacity);
}
