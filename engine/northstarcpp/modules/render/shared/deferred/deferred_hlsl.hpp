// NorthStar native D3D12 deferred-lighting resolve.
// RAGE/ZF-inspired MRT separation, but original shader implementation for
// the current engine materials and stable plugin ABI.
#pragma once
namespace northstarcpp::shaders {
inline constexpr char deferred_light_shader[] = R"(
cbuffer LightingCamera : register(b0) {
    row_major float4x4 inverse_vp;
    float4 camera_world;
    float4 viewport_size; // width, height, reciprocal width, reciprocal height
    uint4 tile_info;      // columns, rows, light_count, tile_size (32)
    float4 ao_info;       // enable, world radius, intensity, surface bias
    float4 camera_forward_csm; // camera forward xyz + cascade count
    row_major float4x4 sun_shadow_vp[3];
    float4 shadow_info;   // enabled, texel size, depth bias, PCSS soft filter
    float4 shadow_splits; // far distance of cascades 0,1,2, depth blend fraction
    float4 hdr_settings; // hdr enabled, reserved...
    float4 cascade_depth_bias; // per-cascade normalized depth bias
    float4 height_fog_parameters; // density, reserved, reflections, skylight
    float4 sun_light_direction;  // xyz: world-to-sun, w: daylight multiplier
    float4 pcss_filter; // enabled, tan(sun radius), max kernel in texels, quality
    float4 pcss_cascade_lod; // x=adaptive LOD
    float4 weather_cloud_layers[3];
};
Texture2D<float4> g_albedo : register(t0);    // linear RGB + coverage alpha
Texture2D<float4> g_normal : register(t1);    // world normal, signed roughness
Texture2D<float4> g_surface : register(t2);   // linear emissive RGB, metallic
Texture2D<float> g_depth : register(t3);      // typeless D32 / R32_FLOAT SRV
struct DynamicLight {
    float4 position_range;
    float4 color_intensity;
    float4 direction_cone; // cos(theta) < 0 means point light
};
StructuredBuffer<DynamicLight> dynamic_lights : register(t4);
Buffer<uint> tiled_indices : register(t5);
Texture2DArray<float> sun_shadow_depth : register(t6);
Texture2D<float4> g_auxiliary : register(t7); // G-buffer v2 only
struct FSOut { float4 position : SV_Position; };
FSOut deferred_vs(uint vertex_id : SV_VertexID) {
    FSOut result;
    float2 tex = float2((vertex_id << 1) & 2, vertex_id & 2);
    result.position = float4(tex * float2(2, -2) + float2(-1, 1), 0, 1);
    return result;
}
float3 encode_srgb(float3 c) {
    c = saturate(c);
    return lerp(c * 12.92, 1.055 * pow(c, 1.0 / 2.4) - 0.055,
                step(0.0031308, c));
}
// Shared NorthStar PCSS disk sample positions (same distribution as Vulkan).
static const float2 ns_pcss_disk[24]={
    float2(.10,.04),float2(-.24,.17),float2(.05,-.30),float2(.34,-.13),
    float2(-.08,.43),float2(-.44,-.18),float2(.43,.32),float2(.17,-.51),
    float2(-.51,.37),float2(-.29,-.56),float2(.65,-.01),float2(.50,-.43),
    float2(-.05,.69),float2(-.70,-.06),float2(.06,-.75),float2(.73,.20),
    float2(-.65,-.46),float2(-.41,.71),float2(.48,.67),float2(.78,-.34),
    float2(-.82,.27),float2(.30,-.87),float2(-.17,-.94),float2(.87,.49)
};
float ns_shadow_pcf3(int2 pixel,int texels,uint cascade,float receiver) {
    float visible=0.;
    [unroll]for(int y=-1;y<=1;++y)
      [unroll]for(int x=-1;x<=1;++x) {
        int2 xy=clamp(pixel+int2(x,y),0,texels-1);
        visible+=receiver<=sun_shadow_depth.Load(int4(xy,int(cascade),0))?1.:0.;
      }
    return visible/9.;
}
float sample_sun_cascade(float3 world,uint cascade) {
    row_major float4x4 light_vp=sun_shadow_vp[cascade];
    float4 clip=mul(float4(world,1),light_vp);
    float3 q=clip.xyz/max(abs(clip.w),1.e-6);
    float2 uv=q.xy*float2(.5,-.5)+float2(.5,.5);
    if(any(uv<0.)||any(uv>1.)||q.z<=0.||q.z>=1.)return 1.;
    int texels=int(1.0/shadow_info.y);
    int2 pixel=clamp(int2(uv*texels),0,texels-1);
    float compare_depth=q.z-cascade_depth_bias[cascade];
    // Cascade 0 keeps highest available quality. Middle cascade uses
    // one tier less, far cascade uses a stable 3x3 contact filter.
    if(pcss_filter.x<.5 || (pcss_cascade_lod.x>.5 && cascade>=2))
        return ns_shadow_pcf3(pixel,texels,cascade,compare_depth);
    float quality=max(1.,pcss_filter.w-
        (pcss_cascade_lod.x>.5?float(cascade):0.));
    int blocker_taps=quality<1.5?8:(quality<2.5?12:16);
    int filter_taps=quality<1.5?12:(quality<2.5?16:24);
    float search_radius=min(pcss_filter.z,6.);
    float blocker_sum=0.;
    int blocker_count=0;
    [loop]for(int i=0;i<16;++i) {
        if(i>=blocker_taps)break;
        int2 xy=clamp(pixel+int2(round(ns_pcss_disk[i]*search_radius)),
                      0,texels-1);
        float depth=sun_shadow_depth.Load(int4(xy,int(cascade),0));
        if(depth<compare_depth) {
            blocker_sum+=depth;
            ++blocker_count;
        }
    }
    if(blocker_count==0)return 1.;
    float blocker_depth=blocker_sum/float(blocker_count);
    // Shadow depth is orthographic: convert normalized depth separation to
    // physical caster/receiver distance and project angular light radius.
    float depth_per_metre=max(1.e-7,length(float3(
        light_vp[0][2],light_vp[1][2],light_vp[2][2])));
    float texels_per_metre=.5*texels*length(float3(
        light_vp[0][0],light_vp[1][0],light_vp[2][0]));
    float metres=max(0.,compare_depth-blocker_depth)/depth_per_metre;
    float penumbra=clamp(metres*pcss_filter.y*texels_per_metre,
                         .65,pcss_filter.z);
    if(penumbra<=1.05)
        return ns_shadow_pcf3(pixel,texels,cascade,compare_depth);
    float visible=0.;
    [loop]for(int i=0;i<24;++i) {
        if(i>=filter_taps)break;
        int2 xy=clamp(pixel+int2(round(ns_pcss_disk[i]*penumbra)),
                      0,texels-1);
        float depth=sun_shadow_depth.Load(int4(xy,int(cascade),0));
        visible+=compare_depth<=depth?1.:0.;
    }
    return visible/float(filter_taps);
}
// World-space cloud column attenuation driven by engine.sky.
float weather_hash(uint2 cell) {
    cell=cell&255u;
    uint n=cell.x*0x9e3779b9u ^ cell.y*0x85ebca6bu;
    n^=n>>16;n*=0x7feb352du;n^=n>>15;n*=0x846ca68bu;n^=n>>16;
    return float(n&0x00ffffffu)*(1.0/16777216.0);
}
float weather_field(float2 p) {
    float2 c=floor(p),f=frac(p);
    f=f*f*(3-2*f);
    uint2 cell=(uint2)(int2)c;
    float a=lerp(weather_hash(cell),weather_hash(cell+uint2(1,0)),f.x);
    float b=lerp(weather_hash(cell+uint2(0,1)),
                 weather_hash(cell+uint2(1,1)),f.x);
    return lerp(a,b,f.y);
}
float weather_cloud_optical_depth(float3 world,float3 sun,float4 layer,
                                  float scale,float2 origin) {
    float altitude=layer.x-world.y;
    if(layer.y<=0.0 || altitude<=0.0)return 0.0;
    // Trace toward the sun, then look up the weather front upstream of its wind.
    float2 projected=world.xz+sun.xz*(altitude/max(sun.y,.075));
    float2 coords=(projected-layer.zw*1000.0)/scale+origin;
    float front=.66*weather_field(coords)+.34*weather_field(coords*2.0);
    float threshold=.67-.24*saturate(layer.y);
    float cover=smoothstep(threshold-.10,threshold+.11,front);
    float horizon=smoothstep(.035,.12,sun.y);
    float above=smoothstep(0.0,180.0,altitude);
    return layer.y*cover*above*horizon/max(.42,sun.y);
}
float weather_cloud_visibility(float3 world,float3 sun) {
    if(sun.y<=.035)return 1.0;
    float optical_depth=weather_cloud_optical_depth(world,sun,weather_cloud_layers[0],
        1450.0,float2(0.0,0.0));
    optical_depth+=weather_cloud_optical_depth(world,sun,weather_cloud_layers[1],
        2600.0,float2(41.0,11.0));
    optical_depth+=weather_cloud_optical_depth(world,sun,weather_cloud_layers[2],
        2050.0,float2(17.0,59.0));
    return exp(-optical_depth);
}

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

// Bounded screen-space diffusion of directional diffuse irradiance.
float3 ns_skin_reconstruct(float depth,float2 pixel){
    float2 ndc=float2(pixel.x*viewport_size.z*2-1,1-pixel.y*viewport_size.w*2);
    float4 h=mul(float4(ndc,depth,1),inverse_vp);
    return h.xyz/max(abs(h.w),1.e-6)*(h.w<0?-1:1);
}
float3 ns_skin_diffusion(int2 pixel,float depth,float3 world,float3 n,float3 l){
    float nl=saturate(dot(n,l));
    float3 sum=nl.xxx,weight=float3(1,1,1);
    float pixel_m=max(length(ns_skin_reconstruct(depth,float2(pixel)+float2(1.5,.5))-world),.0001);
    int radius=int(clamp(.004/pixel_m,1.,8.)+.5);
    const int2 offsets[8]={int2(1,0),int2(-1,0),int2(0,1),int2(0,-1),
                           int2(1,1),int2(-1,1),int2(1,-1),int2(-1,-1)};
    [unroll]for(int i=0;i<8;++i){
        int2 q=pixel+offsets[i]*radius;
        if(any(q<0)||any(q>=int2(viewport_size.xy)))continue;
        if(int(g_auxiliary.Load(int3(q,0)).w*255+.5)!=3)continue;
        if(g_albedo.Load(int3(q,0)).a<.5)continue;
        float4 nr=g_normal.Load(int3(q,0));
        if(nr.w<=0||dot(nr.xyz,nr.xyz)<.1)continue;
        float3 nn=normalize(nr.xyz);
        float similarity=dot(nn,n);
        if(similarity<.65)continue;
        float d=g_depth.Load(int3(q,0));
        float3 delta=ns_skin_reconstruct(d,float2(q)+.5)-world;
        float dist2=dot(delta,delta);
        if(dist2>.0001||abs(dot(delta,n))>.003)continue;
        float3 w=exp(-dist2*float3(40816.33,173010.38,781250.0))*smoothstep(.65,.95,similarity);
        sum+=w*saturate(dot(nn,l));weight+=w;
    }
    return sum/weight;
}

float4 deferred_ps(FSOut input) : SV_Target {
    int2 pixel = int2(input.position.xy);
    float4 base = g_albedo.Load(int3(pixel, 0));
    // The G-buffer is transparent where the material pass did not rasterize.
    if(int(hdr_settings.y+.5)==8)return float4(base.a.xxx,1);
    clip(base.a - 0.5);
    float4 normal_rough = g_normal.Load(int3(pixel, 0));
    float4 emission_metal = g_surface.Load(int3(pixel, 0));
    float4 aux=hdr_settings.w>0.5?
        g_auxiliary.Load(int3(pixel,0)):float4(1,0,0,0);
    float3 albedo = base.rgb;
    float3 emissive = emission_metal.rgb;
    int debug_mode=int(hdr_settings.y+.5);
    if(debug_mode==1)
        return float4(hdr_settings.x>.5?albedo:encode_srgb(albedo),1);
    if(debug_mode==2)
        return float4(normalize(normal_rough.xyz)*.5+.5,1);
    if(debug_mode==3)
        return float4(abs(normal_rough.a).xxx,1);
    if(debug_mode==4)
        return float4(emission_metal.aaa,1);
    if(debug_mode==9)return float4(aux.rrr,1);
    if(debug_mode==10)return float4(aux.ggg,1);
    if(debug_mode==11)return float4(aux.bbb,1);
    if(debug_mode==15) {
        uint2 tile=min(uint2(input.position.xy)/
                       max(tile_info.w,1u),tile_info.xy-1u);
        uint count=tiled_indices.Load(
            (tile.y*tile_info.x+tile.x)*65u);
        float occupancy=saturate(float(min(count,64u))/64.);
        float3 heat=lerp(float3(.025,.08,.22),float3(.12,.90,.16),
                         smoothstep(0.,.45,occupancy));
        heat=lerp(heat,float3(1.,.24,.03),
                  smoothstep(.4,1.,occupancy));
        if(count==0xffffffffu)heat=float3(1.,0.,1.);
        return float4(heat,1.);
    }
    if(debug_mode==5)
        return float4(hdr_settings.x>.5?emissive:encode_srgb(emissive),1);
    if (normal_rough.a < 0)
        return float4(hdr_settings.x>0.5 ? albedo+emissive :
                      encode_srgb(albedo+emissive),1);
    float rough = clamp(normal_rough.a, 0.04, 1);
    float metal = saturate(emission_metal.a);
    float3 normal = normalize(normal_rough.xyz);
    float depth = g_depth.Load(int3(pixel, 0));
    float2 clipxy = float2(input.position.x * viewport_size.z * 2 - 1,
                         1 - input.position.y * viewport_size.w * 2);
    float4 world_h = mul(float4(clipxy, depth, 1), inverse_vp);
    float3 world = world_h.xyz / max(abs(world_h.w), 1.e-6) *
                   (world_h.w < 0 ? -1 : 1);
    if(debug_mode==6) {
        float z=dot(world-camera_world.xyz,camera_forward_csm.xyz)/
                max(1,hdr_settings.z);
        // Perceptual display curve preserves nearby depth differences.
        // The underlying depth/position reconstruction stays linear.
        return float4(pow(saturate(z),.25).xxx,1);
    }
    float3 light = normalize(sun_light_direction.xyz);
    float3 view = normalize(camera_world.xyz - world);
    float3 half_v = normalize(light + view);
    float NoL = saturate(dot(normal, light));
    float NoV = max(0.001, saturate(dot(normal, view)));
    float NoH = saturate(dot(normal, half_v));
    float VoH = saturate(dot(view, half_v));
    float a = rough * rough;
    float a2 = a * a;
    float d = NoH * NoH * (a2 - 1) + 1;
    float distribution = a2 / max(3.14159265 * d * d, 1.e-5);
    float k = (rough + 1) * (rough + 1) * 0.125;
    float geometry = (NoV / (NoV * (1-k) + k)) * (NoL / (NoL * (1-k) + k));
    float3 f0 = lerp(float3(.04, .04, .04), albedo, metal);
    float3 fresnel = f0 + (1-f0) * pow(1-VoH, 5);
    float3 spec = (distribution * geometry * fresnel) / max(4*NoV*NoL, 0.001);
    spec *= height_fog_parameters.z; // authoring reflection visibility
    float3 diffuse = (1-fresnel) * (1-metal) * albedo / 3.14159265;
    // Stable CSM: linear/logarithmic split blend with small boundary fading.
    // The directional shadow field is evaluated only for in-range receivers.
    float sun_visibility=1.0;
    float camera_distance=dot(world-camera_world.xyz,camera_forward_csm.xyz);
    if(debug_mode==16) {
        float3 tint=camera_distance<shadow_splits.x?
                     float3(.15,.65,1.):
                     (camera_distance<shadow_splits.y?
                      float3(.25,1.,.25):
                      (camera_distance<shadow_splits.z?
                       float3(1.,.62,.1):float3(.12,.12,.12)));
        return float4(shadow_info.x>.5?tint:float3(0.,0.,0.),1.);
    }
    // Back-facing pixels receive no direct sun, so skip CSM/PCF/PCSS taps.
    if(shadow_info.x>0.5 && NoL>0.001 && camera_distance>=0 &&
       camera_distance<=shadow_splits.z) {
        uint cascade=camera_distance<shadow_splits.x?0:
                     (camera_distance<shadow_splits.y?1:2);
        float visibility=sample_sun_cascade(world,cascade);
        if(cascade<2) {
            float end_depth=cascade==0?shadow_splits.x:shadow_splits.y;
            float start_depth=cascade==0?0:shadow_splits.x;
            float width=max(0.01,(end_depth-start_depth)*shadow_splits.w);
            float blend=saturate((camera_distance-(end_depth-width))/width);
            if(blend>0)
                visibility=lerp(visibility,sample_sun_cascade(world,cascade+1),blend);
        }
        sun_visibility=visibility;
    }
    // GPU shadow diagnostics bypass lighting/postfx to reveal the actual
    // cascade visibility and stored light-space depth.
    if(debug_mode==13)return float4(sun_visibility.xxx,1.);
    if(debug_mode==14) {
        float4 q=mul(float4(world,1.),sun_shadow_vp[0]);
        float2 uv=q.xy/max(.00001,abs(q.w))*float2(.5,-.5)+float2(.5,.5);
        int resolution=int(1./shadow_info.y);
        int2 coord=clamp(int2(uv*resolution),0,resolution-1);
        float d=sun_shadow_depth.Load(int4(coord,0,0));
        return float4(d.xxx,1.);
    }
    // Opt-in, low-cost view-space ambient occlusion prototype:
    // eight depth samples reconstructed in world space. Applied to ambient
    // only, never to direct light or emissive. A separate denoised SSAO
    // render pass remains a later optimization.
    float ao=1.0;
    if (ao_info.x > 0.5 || debug_mode==7) {
        static const int2 taps[8]={
            int2(-3,-1),int2(3,1),int2(-1,3),int2(1,-3),
            int2(-5,-4),int2(5,4),int2(-4,5),int2(4,-5)};
        float occlusion=0;
        [unroll] for(int i=0;i<8;++i) {
            int2 coord=clamp(pixel+taps[i],int2(0,0),
                             int2(viewport_size.xy)-int2(1,1));
            float neighbor_depth=g_depth.Load(int3(coord,0));
            if(neighbor_depth>=0.99999)continue;
            float2 neighbor_ndc=float2((coord.x+0.5)*viewport_size.z*2-1,
                                       1-(coord.y+0.5)*viewport_size.w*2);
            float4 h=mul(float4(neighbor_ndc,neighbor_depth,1),inverse_vp);
            float3 nearby=h.xyz/max(abs(h.w),1.e-6)*
                          (h.w<0?-1:1);
            float3 delta=nearby-world;
            float distance_to_sample=length(delta);
            if(distance_to_sample>1.e-5 && distance_to_sample<ao_info.y) {
                float angular=saturate(dot(normal,delta/distance_to_sample)
                                       -ao_info.w);
                occlusion+=angular*saturate(1-distance_to_sample/ao_info.y);
            }
        }
        ao=saturate(1-occlusion*ao_info.z*0.125);
    }
    if(debug_mode==7) return float4(ao.xxx,1);
    // Cloud shadows are direct illumination only; leave ambient and
    // emissive sources independent. No screen-space UV swimming.
    if(NoL>0.001 && sun_light_direction.w>0.0)
        sun_visibility*=weather_cloud_visibility(world,light);
    float3 lit = ns_character_direct(albedo,normal,view,light,rough,metal,aux.w,diffuse,spec,height_fog_parameters.z) *
        (3.0*sun_visibility*sun_light_direction.w) +
        albedo * (.16*ao*saturate(aux.r)*height_fog_parameters.w) + emissive;
    // Diffuse-only correction, center shadow visibility preserved.
    if(int(aux.w*255+.5)==3 && NoL>.001 && sun_visibility>0 && sun_light_direction.w>0){
        float3 filtered=ns_skin_diffusion(pixel,depth,world,normal,light);
        lit+=diffuse*(filtered-NoL)*(1+float3(.20,.10,.045)*(1-NoL))*
             (3.*sun_visibility*sun_light_direction.w);
    }
    // Independent low-cost clearcoat/sheen terms from optional GBuffer v2;
    // legacy materials resolve with aux=(1,0,0,0).
    lit += height_fog_parameters.z*saturate(aux.g)*0.08*NoL*sun_visibility*pow(1-NoV,5);
    lit += height_fog_parameters.z*saturate(aux.b)*albedo*0.06*pow(1-NoV,5);
    // Screen-space tiled forward+ style light list, evaluated in the
    // deferred resolve. Indices were conservatively binned on the CPU.
    // An overflow tile evaluates all sources rather than losing lights.
    if (tile_info.z != 0) {
        uint2 tile = min(uint2(input.position.xy) / tile_info.w, tile_info.xy-1);
        uint tile_start = (tile.y * tile_info.x + tile.x) * 65;
        uint candidate_count = tiled_indices.Load(tile_start);
        bool fallback = candidate_count == 0xffffffffu;
        uint candidate_end = fallback ? tile_info.z : min(candidate_count, 64u);
        [loop] for (uint n=0; n<candidate_end; ++n) {
            uint light_index = fallback ? n : tiled_indices.Load(tile_start + 1 + n);
            if (light_index >= tile_info.z) continue;
            DynamicLight source = dynamic_lights[light_index];
            // ABI v1 semantic extension: -3 sky ambient, -2 directional,
            // -1 point, 0..1 spotlight. Both global kinds skip radial culling.
            float kind = source.direction_cone.w;
            if(kind <= -2.5) {
                lit += albedo*source.color_intensity.rgb*
                    (source.color_intensity.a*ao*saturate(aux.r));
                continue;
            }
            float3 local_light;
            float attenuation = 1.0;
            if(kind <= -1.5) {
                local_light=normalize(-source.direction_cone.xyz);
            } else {
                float3 to_light = source.position_range.xyz-world;
                float dist2 = dot(to_light,to_light);
                float radius = source.position_range.w;
                if (dist2 >= radius*radius || radius <= 0) continue;
                float inv_dist = rsqrt(max(dist2, 1.e-6));
                local_light = to_light*inv_dist;
                attenuation = saturate(1-sqrt(dist2)/radius);
                attenuation *= attenuation;
            }
            float local_NoL = saturate(dot(normal,local_light));
            if (local_NoL <= 0) continue;
            if (kind >= 0) {
                float3 spot_axis=normalize(source.direction_cone.xyz);
                float spot_angle=dot(spot_axis,-local_light);
                attenuation *= smoothstep(source.direction_cone.w,
                    min(1.0,source.direction_cone.w+0.08),spot_angle);
            }
            if (attenuation <= 0) continue;
            float3 local_half = normalize(local_light+view);
            float local_NoH = saturate(dot(normal,local_half));
            float local_VoH = saturate(dot(view,local_half));
            float local_denom=local_NoH*local_NoH*(a2-1)+1;
            float local_distribution=a2/max(3.14159265*local_denom*local_denom,1.e-5);
            float local_geometry=(NoV/(NoV*(1-k)+k))*
                (local_NoL/(local_NoL*(1-k)+k));
            float3 local_fresnel=f0+(1-f0)*pow(1-local_VoH,5);
            float3 local_spec=(local_distribution*local_geometry*local_fresnel)/
                max(4*NoV*local_NoL,0.001);
            local_spec*=height_fog_parameters.z;
            float3 local_diffuse=(1-local_fresnel)*(1-metal)*albedo/3.14159265;
            lit += ns_character_direct(albedo,normal,view,local_light,rough,metal,aux.w,local_diffuse,local_spec,height_fog_parameters.z)*attenuation*
                source.color_intensity.rgb*source.color_intensity.a;
        }
    }
    // Original analytic atmospheric perspective, independent of HDR.
    // No new samples/RTs: a distance-aware exponential height integral.
    // A dedicated volumetric light-scattering pass remains separate.
    if(height_fog_parameters.x>0.0) {
        float visibility_distance=length(world-camera_world.xyz);
        // Exact line integral of an exponential vertical fog profile.
        float yDelta=clamp(-.025*(world.y-camera_world.y),-8.,8.);
        float ratio=abs(yDelta)<.001?
            (1.+.5*yDelta+yDelta*yDelta/6.):
            (exp(yDelta)-1.)/yDelta;
        float extinction=min(20.0,
            height_fog_parameters.x*visibility_distance*
            clamp(exp(clamp(-.025*camera_world.y,-8.,8.))*ratio,.01,8.));
        float haze=min(.96,1.0-exp(-extinction));
        lit=lerp(lit,float3(.23,.315,.395),haze);
    }
    return float4(hdr_settings.x>0.5 ? max(lit,0) : encode_srgb(lit),1);
}
)";
}
