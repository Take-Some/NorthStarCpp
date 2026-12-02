// Shared GPU PBR shader program for all first-class NorthStar render providers.
#pragma once
namespace northstarcpp::shaders {
inline constexpr char authored_material_shader[] = R"(
cbuffer Camera : register(b0) {
    row_major float4x4 view_projection;
    float4 camera_world;
};
cbuffer Material : register(b1) {
    float4 base_color;
    float4 factors; // x=roughness,y=metallic,z=unlit,w=reserved
    uint4 present;  // x is bitmask of available textures
#if defined(NS_GPU_RIGID)
    row_major float4x4 rigid_world;
#endif
};
Texture2D base_map : register(t0);
Texture2D normal_map : register(t1);
Texture2D rough_map : register(t2);
Texture2D metal_map : register(t3);
Texture2D emissive_map : register(t4);
#if defined(NS_D3D11_DYNAMIC_LIGHTS)
struct NorthStarGpuLight {
    float4 position_range;
    float4 color_intensity;
    float4 direction_cone;
};
cbuffer DynamicLights : register(b3) {
    float4 ns_light_count;
    NorthStarGpuLight ns_lights[256];
};
#endif
#ifndef NS_GRAPH_EXEC
#define NS_GRAPH_EXEC(p)
#endif
#ifndef NS_GRAPH_BASE
#define NS_GRAPH_BASE(p) float4(1,1,1,1)
#endif
#ifndef NS_GRAPH_ROUGH
#define NS_GRAPH_ROUGH(p) float4(factors.x,factors.x,factors.x,factors.x)
#endif
#ifndef NS_GRAPH_METAL
#define NS_GRAPH_METAL(p) float4(factors.y,factors.y,factors.y,factors.y)
#endif
#ifndef NS_GRAPH_EMISSIVE
#define NS_GRAPH_EMISSIVE(p) float4(0,0,0,0)
#endif
#ifndef NS_GRAPH_AO
#define NS_GRAPH_AO(p) float4(1,1,1,1)
#endif
#ifndef NS_GRAPH_CLEARCOAT
#define NS_GRAPH_CLEARCOAT(p) float4(0,0,0,0)
#endif
#ifndef NS_GRAPH_SHEEN
#define NS_GRAPH_SHEEN(p) float4(0,0,0,0)
#endif
#ifndef NS_GRAPH_OPACITY
#define NS_GRAPH_OPACITY(p) float4(1,1,1,1)
#endif
#ifndef NS_BLEND_MODE
#define NS_BLEND_MODE 0
#endif
#ifndef NS_ALPHA_CUTOFF
#define NS_ALPHA_CUTOFF 0.5
#endif
SamplerState material_sampler : register(s0);
#if defined(NS_GPU_SKINNING)
cbuffer NativeSkinPalette : register(b2) {
    row_major float4x4 native_skin_bones[256];
};
struct V {
    float3 pos:POSITION;float3 normal:NORMAL;float2 uv:TEXCOORD0;
    uint4 joints0:BLENDINDICES0;uint4 joints1:BLENDINDICES1;
    float4 weights0:BLENDWEIGHT0;float4 weights1:BLENDWEIGHT1;
};
#else
struct V {float3 pos:POSITION;float3 normal:NORMAL;float2 uv:TEXCOORD0;};
#endif
struct P {float4 clip:SV_Position;float3 world:TEXCOORD1;
          float3 normal:NORMAL;float2 uv:TEXCOORD0;};
P material_vs(V v) {
    P p;
#if defined(NS_GPU_SKINNING)
    float4 world=float4(0,0,0,0);
    float3 normal=float3(0,0,0);
    [unroll]for(uint i=0;i<4;++i) {
        if(v.weights0[i]>0) {
            uint joint=v.joints0[i];
            world+=mul(float4(v.pos,1),native_skin_bones[joint])*v.weights0[i];
            normal+=mul(v.normal,(float3x3)native_skin_bones[joint])*v.weights0[i];
        }
        if(v.weights1[i]>0) {
            uint joint=v.joints1[i];
            world+=mul(float4(v.pos,1),native_skin_bones[joint])*v.weights1[i];
            normal+=mul(v.normal,(float3x3)native_skin_bones[joint])*v.weights1[i];
        }
    }
    p.clip=mul(world,view_projection);
    p.world=world.xyz;p.normal=normal;
#elif defined(NS_GPU_RIGID)
    float4 world=mul(float4(v.pos,1),rigid_world);
    p.clip=mul(world,view_projection);
    p.world=world.xyz;
    p.normal=normalize(mul(v.normal,(float3x3)rigid_world));
#else
    p.clip=mul(float4(v.pos,1),view_projection);
    p.world=v.pos;p.normal=v.normal;
#endif
    p.uv=v.uv;
    return p;
}
// Indexed GPU instancing: t5 points to an array of 64-byte row-major
// world matrices. The root SRV is rebased to each draw group, therefore
// SV_InstanceID indexes this group's first instance at zero.
#if defined(NS_GPU_RIGID_INSTANCED)
struct NorthStarInstanceWorld { row_major float4x4 transform; };
StructuredBuffer<NorthStarInstanceWorld> northstar_instance_worlds : register(t5);
P material_instanced_vs(V v, uint instance_id : SV_InstanceID) {
    P p;
    row_major float4x4 transform=northstar_instance_worlds[instance_id].transform;
    float4 world=mul(float4(v.pos,1),transform);
    p.clip=mul(world,view_projection);
    p.world=world.xyz;
    p.normal=normalize(mul(v.normal,(float3x3)transform));
    p.uv=v.uv;
    return p;
}
#endif
float3 srgb_encode(float3 c) {
    c=saturate(c);
    return lerp(c*12.92,1.055*pow(c,1.0/2.4)-0.055,step(0.0031308,c));
}
float3 material_forward_output(float3 linear_color) {
#if defined(NS_HDR_OUTPUT)
    return max(linear_color,0);
#else
    return srgb_encode(linear_color);
#endif
}
float3 material_surface_normal(P p,float4 graph_normal) {
    float3 n=normalize(p.normal);
#if defined(NS_GRAPH_NORMAL)
    bool use_bump=true; // connected graph Normal overrides the texture slot
#else
    bool use_bump=(present.x & 2u)!=0u;
#endif
    if(use_bump) {
        float2 du=ddx(p.uv),dv=ddy(p.uv);
        float3 dx=ddx(p.world),dy=ddy(p.world);
        float3 tangent=dx*dv.y-dy*du.y;
        float3 bitangent=dy*du.x-dx*dv.x;
        if(dot(tangent,tangent)>1.e-8 && dot(bitangent,bitangent)>1.e-8) {
            tangent=normalize(tangent);
            bitangent=normalize(bitangent);
#if defined(NS_GRAPH_NORMAL)
            // Graph Normal is tangent-space [0,1] RGB, not world-space XYZ.
            float3 bump=graph_normal.xyz*2.0-1.0;
#else
            float3 bump=normal_map.Sample(material_sampler,p.uv).rgb*2.0-1.0;
#endif
            if(dot(bump,bump)>1.e-8)
                n=normalize(tangent*bump.x+bitangent*bump.y+n*bump.z);
        }
    }
    return n;
}
#ifdef NS_TERRAIN_SPLAT
float4 ns_terrain_atlas(Texture2D tex,float2 uv,uint layer) {
    uint w,h;tex.GetDimensions(w,h);
    float2 size=float2(w,h),cell=size*.5,inner=cell-16.;
    float2 tile=float2(layer%2,layer/2)*cell;
    return tex.SampleGrad(material_sampler,(tile+8.+frac(uv)*inner)/size,ddx(uv)*inner/size,ddy(uv)*inner/size);
}
struct NsTerrainSurface {float4 base;float3 bump;float2 rm;float3 emissive;};
NsTerrainSurface ns_terrain_surface(P p) {
    uint mw,mh;metal_map.GetDimensions(mw,mh);
    float2 size=float2(mw,mh);
    float2 mask_uv=(saturate(p.uv)*(size-1.)+.5)/size;
    float4 weights=max(metal_map.Sample(material_sampler,mask_uv),0);
    float total=dot(weights,float4(1,1,1,1));
    weights=total>1.e-5?weights/total:float4(1,0,0,0);
    float2 uv=p.world.xz/16.;
    NsTerrainSurface s;s.base=0;s.bump=0;s.rm=0;s.emissive=0;
    [unroll]for(uint i=0;i<4;++i) {
        s.base+=weights[i]*ns_terrain_atlas(base_map,uv,i);
        s.bump+=weights[i]*(ns_terrain_atlas(normal_map,uv,i).xyz*2.-1.);
        s.rm+=weights[i]*ns_terrain_atlas(rough_map,uv,i).rg;
        s.emissive+=weights[i]*ns_terrain_atlas(emissive_map,uv,i).rgb;
    }
    return s;
}
float3 ns_terrain_normal(P p,float3 bump) {
    float3 n=normalize(p.normal);
    float2 uv=p.world.xz/16.,du=ddx(uv),dv=ddy(uv);
    float3 dx=ddx(p.world),dy=ddy(p.world);
    float det=du.x*dv.y-du.y*dv.x;
    if(abs(det)<1.e-8||dot(bump,bump)<1.e-8)return n;
    float3 t=(dx*dv.y-dy*du.y)/det,b=(dy*du.x-dx*dv.x)/det;
    t-=n*dot(n,t);if(dot(t,t)<1.e-8)return n;t=normalize(t);
    b-=n*dot(n,b)+t*dot(t,b);if(dot(b,b)<1.e-8)return n;b=normalize(b);
    return normalize(t*bump.x+b*bump.y+n*bump.z);
}
#endif

// Character shading v1: local dielectric lobes; no screen-space diffusion.
float3 ns_char_basis(float3 n){
    return normalize(cross(abs(n.z)<.9?float3(0,0,1):float3(0,1,0),n));
}
float3 ns_char_lobe(float3 n,float3 v,float3 l,float3 h,float r,float f0){
    float nv=max(.001,dot(n,v)),nl=max(.001,dot(n,l)),nh=saturate(dot(n,h));
    float vh=saturate(dot(v,h)),a=r*r,a2=a*a,d=nh*nh*(a2-1)+1;
    float k=(r+1)*(r+1)*.125;
    float g=(nv/(nv*(1-k)+k))*(nl/(nl*(1-k)+k));
    float f=f0+(1-f0)*pow(1-vh,5);
    return a2*g*f/max(3.14159265*d*d*4*nv*nl,1.e-6);
}
float3 ns_character_direct(float3 base,float3 n,float3 v,float3 l,float rough,float metal,
                           float code,float3 diffuse,float3 spec,float spec_scale){
    float nl=saturate(dot(n,l));
    int model=int(code*255+.5);
    if(model==0||nl<=0)return (diffuse+spec)*nl;
    float3 hv=l+v;
    if(dot(hv,hv)<1.e-10)return diffuse*nl;
    float3 h=normalize(hv);
    if(model==1||model==3){
        // Local wrapped/tinted diffuse and two dielectric lobes. No backface
        // illumination, so the existing shadow receiver remains authoritative.
        float3 spread=diffuse*nl*(1+float3(.20,.10,.045)*(1-nl));
        float3 gloss=.78*ns_char_lobe(n,v,l,h,max(.16,rough),.028)
                    +.22*ns_char_lobe(n,v,l,h,max(.10,rough*.52),.04);
        return spread+gloss*(nl*spec_scale);
    }
    if(model==2){
        float3 gloss=.65*ns_char_lobe(n,v,l,h,max(.09,rough*.70),.025)
                    +.35*ns_char_lobe(n,v,l,h,max(.045,rough*.35),.025);
        return diffuse*nl+gloss*(nl*spec_scale);
    }
    if(model>=16){
        float phi=float(model-16)*3.14159265/239.;
        float3 axis=ns_char_basis(n),other=cross(n,axis);
        float3 t=axis*cos(phi)+other*sin(phi),b=cross(n,t);
        float ax=max(.035,rough*rough*.45),ay=max(.07,rough*rough*2.2);
        float nh=max(.001,dot(n,h)),nv=max(.001,dot(n,v));
        float x=dot(t,h)/ax,y=dot(b,h)/ay;
        float den=x*x+y*y+nh*nh;
        float D=1/max(3.14159265*ax*ay*den*den,1.e-6);
        float vl=length(float2(ax*dot(t,v),ay*dot(b,v)))/nv;
        float ll=length(float2(ax*dot(t,l),ay*dot(b,l)))/max(nl,.001);
        float G=2/(sqrt(1+vl*vl)+sqrt(1+ll*ll));
        float F=.04+.96*pow(1-saturate(dot(v,h)),5);
        return diffuse*nl+float3(1,1,1)*(D*G*F/max(4*nv,.004))*spec_scale;
    }
    return (diffuse+spec)*nl;
}
float ns_character_code(P p,float3 n){
    int model=int(factors.w+.5);
    if(model==4)return 3./255.;
    if(model==1||model==2)return float(model)/255.;
    if(model!=3)return 0.;
    float2 du=ddx(p.uv),dv=ddy(p.uv);
    float3 dx=ddx(p.world),dy=ddy(p.world);
    float det=du.x*dv.y-du.y*dv.x;
    float3 axis=ns_char_basis(n),other=cross(n,axis),t=axis;
    if(abs(det)>1.e-10){
        float3 U=(dx*dv.y-dy*du.y)/det;
        float3 V=(dy*du.x-dx*dv.x)/det;
        float2 flow=float2(0,1);
        if((present.x&8u)!=0u){
            float2 rg=metal_map.SampleGrad(material_sampler,p.uv,du,dv).rg*2.-1.;
            if(dot(rg,rg)>.0025)flow=normalize(rg);
        }
        t=U*flow.x+V*flow.y;
        t-=n*dot(n,t);
        t=dot(t,t)>1.e-12?normalize(t):axis;
    }
    float phi=frac(atan2(dot(t,other),dot(t,axis))/3.14159265);
    return (16.+floor(phi*239.+.5))/255.;
}

float4 material_ps(P p):SV_Target {
    NS_GRAPH_EXEC(p)
#ifdef NS_TERRAIN_SPLAT
    NsTerrainSurface terrain=ns_terrain_surface(p);
    float3 albedo=terrain.base.rgb;
    float3 n=ns_terrain_normal(p,terrain.bump);
    float rough=max(.04,saturate(terrain.rm.x));
    float metal=saturate(terrain.rm.y);
    float3 emissive=terrain.emissive;
    float opacity=1.;
#else
    float4 authored_color=NS_GRAPH_BASE(p);
    float4 source_albedo=(present.x & 1u)?base_map.Sample(material_sampler,p.uv):float4(1,1,1,1);
    float3 albedo=base_color.rgb*authored_color.rgb*source_albedo.rgb;
#if defined(NS_GRAPH_NORMAL)
    float3 n=material_surface_normal(p,NS_GRAPH_NORMAL(p));
#else
    float3 n=material_surface_normal(p,float4(0.5,0.5,1,1));
#endif
    float rough=saturate((NS_GRAPH_ROUGH(p)).x);
    float metal=saturate((NS_GRAPH_METAL(p)).x);
    if(present.x & 4)rough*=rough_map.Sample(material_sampler,p.uv).r;
    if(present.x & 8)metal*=metal_map.Sample(material_sampler,p.uv).r;
    rough=max(0.04,rough);
    float3 emissive=(present.x & 16)?
        emissive_map.Sample(material_sampler,p.uv).rgb:float3(0,0,0);
    emissive+=(NS_GRAPH_EMISSIVE(p)).rgb;
    float opacity=saturate(base_color.a*authored_color.a*source_albedo.a*
        (NS_GRAPH_OPACITY(p)).x);
#endif
#if NS_BLEND_MODE == 1
    clip(opacity - NS_ALPHA_CUTOFF);
#endif
    if(factors.z>0.5)return float4(material_forward_output(albedo+emissive),opacity);
    float3 light=normalize(float3(0.45,0.82,0.30));
    float3 view=normalize(camera_world.xyz-p.world);
    // Thin wetness shell: Schlick dielectric reflection, straight alpha.
    // Transmitted background is preserved by hardware blending, not refracted.
    if(int(factors.w+.5)==5){
        float nv=dot(n,view);
        clip(nv-.0001);
        float F=.0204+.9796*pow(1-saturate(nv),5);
        float3 h=light+view;
        float spec=dot(h,h)>1.e-10?
            ns_char_lobe(n,view,light,normalize(h),max(.09,rough),.0204).x:0.;
        float3 reflection=float3(.32,.40,.50)+min(spec*saturate(dot(n,light))*2.,2.);
        return float4(material_forward_output(reflection),saturate(F*opacity));
    }
    float3 half_v=normalize(light+view);
    float NoL=saturate(dot(n,light));
    float NoV=max(0.001,saturate(dot(n,view)));
    float NoH=saturate(dot(n,half_v));
    float VoH=saturate(dot(view,half_v));
    float alpha=rough*rough;
    float a2=alpha*alpha;
    float denom=NoH*NoH*(a2-1)+1;
    float distribution=a2/max(3.14159265*denom*denom,1.e-5);
    float k=(rough+1)*(rough+1)*0.125;
    float geom=(NoV/(NoV*(1-k)+k))*(NoL/(NoL*(1-k)+k));
    float3 f0=lerp(float3(.04,.04,.04),albedo,metal);
    float3 fresnel=f0+(1-f0)*pow(1-VoH,5);
    float3 spec=(distribution*geom*fresnel)/max(4*NoV*NoL,0.001);
    float3 diffuse=(1-fresnel)*(1-metal)*albedo/3.14159265;
    float ao=saturate((NS_GRAPH_AO(p)).x);
    float clearcoat=saturate((NS_GRAPH_CLEARCOAT(p)).x);
    float sheen=saturate((NS_GRAPH_SHEEN(p)).x);
    float code=ns_character_code(p,n);
    float3 lit=ns_character_direct(albedo,n,view,light,rough,metal,code,diffuse,spec,1.)*3.0+albedo*(0.16*ao)+emissive;
    // Match the deferred auxiliary PBR terms, with the forward light
    // model's own NoL/NoV. This is a real shader contribution.
    lit+=clearcoat*0.08*NoL*pow(1-NoV,5);
    lit+=sheen*albedo*0.06*pow(1-NoV,5);
#if defined(NS_D3D11_DYNAMIC_LIGHTS)
    // Backend-neutral light ABI: 256 sources, copied to GPU b3.
    // No silent CPU light averaging or per-vertex substitution.
    [loop]for(uint i=0;i<(uint)min(ns_light_count.x,256.0);++i) {
        NorthStarGpuLight source=ns_lights[i];
        float3 relative=source.position_range.xyz-p.world;
        float distance=length(relative);
        if(distance>=source.position_range.w||distance<.0001)continue;
        float3 light_dir=relative/distance;
        float falloff=saturate(1.0-distance/source.position_range.w);
        float attenuation=falloff*falloff;
        if(source.direction_cone.w>=0.0) {
            float3 spot_dir=normalize(source.direction_cone.xyz);
            float cone=dot(spot_dir,-light_dir);
            attenuation*=smoothstep(source.direction_cone.w,
                min(1.0,source.direction_cone.w+0.1),cone);
        }
        float point_nol=saturate(dot(n,light_dir));
        if(point_nol<=0.0)continue;
        float3 point_half=normalize(light_dir+view);
        float point_noh=saturate(dot(n,point_half));
        float point_voh=saturate(dot(view,point_half));
        float point_denom=point_noh*point_noh*(a2-1)+1;
        float point_distribution=a2/max(3.14159265*point_denom*point_denom,1.e-5);
        float point_geom=(NoV/(NoV*(1-k)+k))*
                         (point_nol/(point_nol*(1-k)+k));
        float3 point_fresnel=f0+(1-f0)*pow(1-point_voh,5);
        float3 point_spec=(point_distribution*point_geom*point_fresnel)/
            max(4*NoV*point_nol,.001);
        float3 point_diff=(1-point_fresnel)*(1-metal)*albedo/3.14159265;
        lit+=ns_character_direct(albedo,n,view,light_dir,rough,metal,code,point_diff,point_spec,1.)*
            source.color_intensity.rgb*source.color_intensity.w*attenuation;
    }
#endif
    return float4(material_forward_output(lit),opacity);
}
// Deferred geometry: compact 3-MRT layout, no redundant world-position RT.
// Pixel coverage lives in g_albedo alpha. The depth SRV reconstructs position.
struct GBufferOut {
    float4 albedo_coverage : SV_Target0;
    float4 normal_roughness : SV_Target1;
    float4 emissive_metallic : SV_Target2;
#if defined(NS_GBUFFER_V2)
    float4 auxiliary : SV_Target3;
#endif
};
GBufferOut material_gbuffer_ps(P p) {
    NS_GRAPH_EXEC(p)
    GBufferOut result;
#ifdef NS_TERRAIN_SPLAT
    NsTerrainSurface terrain=ns_terrain_surface(p);
    float3 albedo=terrain.base.rgb;
    float3 n=ns_terrain_normal(p,terrain.bump);
    float rough=max(.04,saturate(terrain.rm.x));
    float metal=saturate(terrain.rm.y);
    float3 emissive=terrain.emissive;
    float opacity=1.;
#else
    float4 authored_color=NS_GRAPH_BASE(p);
    float4 source_albedo=(present.x & 1u)?base_map.Sample(material_sampler,p.uv):float4(1,1,1,1);
    float3 albedo=base_color.rgb*authored_color.rgb*source_albedo.rgb;
#if defined(NS_GRAPH_NORMAL)
    float3 n=material_surface_normal(p,NS_GRAPH_NORMAL(p));
#else
    float3 n=material_surface_normal(p,float4(0.5,0.5,1,1));
#endif
    float rough=saturate((NS_GRAPH_ROUGH(p)).x);
    float metal=saturate((NS_GRAPH_METAL(p)).x);
    if(present.x & 4) rough*=rough_map.Sample(material_sampler,p.uv).r;
    if(present.x & 8) metal*=metal_map.Sample(material_sampler,p.uv).r;
    rough=max(0.04,rough);
    float3 emissive=(present.x & 16)?
        emissive_map.Sample(material_sampler,p.uv).rgb:float3(0,0,0);
    emissive+=(NS_GRAPH_EMISSIVE(p)).rgb;
    float opacity=saturate(base_color.a*authored_color.a*source_albedo.a*
        (NS_GRAPH_OPACITY(p)).x);
#endif
#if NS_BLEND_MODE == 1
    clip(opacity - NS_ALPHA_CUTOFF);
#endif
    result.albedo_coverage=float4(saturate(albedo),opacity);
    result.normal_roughness=float4(n,factors.z>0.5?-rough:rough);
    result.emissive_metallic=float4(emissive,saturate(metal));
#if defined(NS_GBUFFER_V2)
    result.auxiliary=float4(
        saturate(NS_GRAPH_AO(p).x),
        saturate(NS_GRAPH_CLEARCOAT(p).x),
        saturate(NS_GRAPH_SHEEN(p).x),ns_character_code(p,n));
#endif
    return result;
}
)";
 } // namespace northstarcpp::shaders
