#version 450
#extension GL_GOOGLE_include_directive : require
layout(set=0,binding=0) uniform sampler2D g_albedo;
layout(set=0,binding=1) uniform sampler2D g_normal;
layout(set=0,binding=2) uniform sampler2D g_surface;
layout(set=0,binding=3) uniform sampler2D g_depth;
struct GpuLight {
    vec4 position_range;
    vec4 color_intensity;
    vec4 direction_cone;
};
layout(set=0,binding=4,std430) readonly buffer DynamicLighting {
    vec4 source_count; // count, selected sun index+1, authored/Sky ambient present, reserved
    GpuLight sources[];
} lighting;
layout(set=0,binding=5,std430) readonly buffer TiledLights {
    uint indices[];
} tiled;
#ifdef NS_GBUFFER_V2
layout(set=0,binding=6) uniform sampler2D g_auxiliary;
#endif
#ifdef NS_SSAO_HALF
layout(set=0,binding=7) uniform sampler2D g_half_ssao;
#endif
#ifdef NS_CSM
layout(set=0,binding=8) uniform sampler2DArray directional_shadow;
layout(set=0,binding=9,std140) uniform ShadowMatrices {
    mat4 light_vp[3];
    vec4 cascade_splits;
    vec4 sun_direction; // authoritative engine.sky vector, w=daylight
    vec4 pcss_filter; // enabled, tan(angular radius), max texels, quality
    vec4 pcss_cascade_lod; // x: cascade budget, y: QA
} shadow_data;
#endif
layout(set=0,binding=10,std140) uniform DeferredWeather {
    vec4 sun; // world-to-sun direction, intensity
    vec4 cloud_layers[3];
} weather;
layout(push_constant) uniform Push {
    vec4 sky;
    vec4 mode;
    vec4 camera;     // xyz, yaw
    vec4 projection; // pitch, near clip, far clip, fov scale
    vec4 viewport;   // width, height, 1/width, 1/height
    vec4 ao; // enabled, world radius, intensity, surface bias
    vec4 film;       // grain, vignette, chromatic (reserved), saturation
    vec4 film_extra; // contrast, exposure EV, reserved, animated frame
} params;
layout(location=0) out vec4 out_color;
const float PI=3.141592653589793;
float saturate(float x){return clamp(x,0.,1.);}
vec3 reconstruct_world(float depth,vec2 pixel) {
    float near_clip=params.projection.y;
    float far_clip=params.projection.z;
    float distance=far_clip*near_clip/max(
        1e-5,far_clip-depth*(far_clip-near_clip));
    vec2 ndc=(pixel*params.viewport.zw)*2.-1.;
    float aspect=params.viewport.x/params.viewport.y;
    float horizontal=ndc.x*distance*aspect/params.projection.w;
    float vertical=-ndc.y*distance/params.projection.w;
    float pitch=params.projection.x;
    float forward=distance*cos(pitch)-vertical*sin(pitch);
    float y=vertical*cos(pitch)+distance*sin(pitch);
    float yaw=params.camera.w;
    return params.camera.xyz+vec3(
        horizontal*cos(yaw)+forward*sin(yaw),
        y,
        -horizontal*sin(yaw)+forward*cos(yaw));
}
// World-space cloud column attenuation driven by engine.sky.
float weather_hash(uvec2 cell) {
    cell&=uvec2(255u);
    uint n=cell.x*0x9e3779b9u ^ cell.y*0x85ebca6bu;
    n^=n>>16;n*=0x7feb352du;n^=n>>15;n*=0x846ca68bu;n^=n>>16;
    return float(n&0x00ffffffu)*(1.0/16777216.0);
}
float weather_field(vec2 p) {
    vec2 c=floor(p),f=fract(p);
    f=f*f*(3.-2.*f);
    uvec2 cell=uvec2(ivec2(c));
    float a=mix(weather_hash(cell),weather_hash(cell+uvec2(1,0)),f.x);
    float b=mix(weather_hash(cell+uvec2(0,1)),
                weather_hash(cell+uvec2(1,1)),f.x);
    return mix(a,b,f.y);
}
float weather_cloud_optical_depth(vec3 world,vec3 sun,vec4 layer,
                                  float scale,vec2 origin) {
    float altitude=layer.x-world.y;
    if(layer.y<=0.0 || altitude<=0.0)return 0.0;
    // Trace toward the sun, then look up the weather front upstream of its wind.
    vec2 projected=world.xz+sun.xz*(altitude/max(sun.y,.075));
    vec2 coords=(projected-layer.zw*1000.0)/scale+origin;
    float front=.66*weather_field(coords)+.34*weather_field(coords*2.0);
    float threshold=.67-.24*clamp(layer.y,0.0,1.0);
    float cover=smoothstep(threshold-.10,threshold+.11,front);
    float horizon=smoothstep(.035,.12,sun.y);
    float above=smoothstep(0.0,180.0,altitude);
    return layer.y*cover*above*horizon/max(.42,sun.y);
}
float weather_cloud_visibility(vec3 world,vec3 sun) {
    if(sun.y<=.035)return 1.0;
    float optical_depth=weather_cloud_optical_depth(world,sun,weather.cloud_layers[0],
        1450.0,vec2(0.0,0.0));
    optical_depth+=weather_cloud_optical_depth(world,sun,weather.cloud_layers[1],
        2600.0,vec2(41.0,11.0));
    optical_depth+=weather_cloud_optical_depth(world,sun,weather.cloud_layers[2],
        2050.0,vec2(17.0,59.0));
    return exp(-optical_depth);
}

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

vec3 brdf(vec3 base,vec3 normal,vec3 view,vec3 light,
          float roughness,float metallic,float code) {
    float nol=saturate(dot(normal,light));
    if(nol<=0.)return vec3(0.);
    float nov=max(.001,saturate(dot(normal,view)));
    vec3 half_dir=normalize(light+view);
    float noh=saturate(dot(normal,half_dir));
    float voh=saturate(dot(view,half_dir));
    float a=roughness*roughness,a2=a*a;
    float denom=noh*noh*(a2-1.)+1.;
    float distribution=a2/max(PI*denom*denom,1e-5);
    float k=(roughness+1.)*(roughness+1.)*.125;
    float geometry=(nov/(nov*(1.-k)+k))*(nol/(nol*(1.-k)+k));
    vec3 f0=mix(vec3(.04),base,metallic);
    vec3 fresnel=f0+(vec3(1.)-f0)*pow(1.-voh,5.);
    vec3 spec=distribution*geometry*fresnel/max(4.*nov*nol,.001);
    spec*=mod(floor(params.film_extra.z/2.),2.)>.5?1.:0.;
    // GPU preview controls only the PBR specular component.
    vec3 diffuse=(vec3(1.)-fresnel)*(1.-metallic)*base/PI;
    return ns_character_direct(base,normal,view,light,roughness,metallic,code,diffuse,spec,mod(floor(params.film_extra.z/2.),2.)>.5?1.:0.);
}
// Deferred lighting writes linear values. On UNORM swapchains we explicitly
// encode only the covered material color; sky clear colors remain the
// authored display SDR values and must not be encoded again.
vec3 encode_material_srgb(vec3 color) {
    vec3 c=clamp(color,0.,1.);
    // Push bit 4 indicates an SRGB swapchain. Hardware performs the
    // transfer there; only UNORM outputs require manual encoding.
    if(mod(floor(params.film_extra.z/16.),2.)>.5)return c;
    return mix(c*12.92,1.055*pow(c,vec3(1./2.4))-.055,
               step(vec3(.0031308),c));
}
vec3 apply_filmic_look(vec3 color,vec2 uv) {
    // Scene-only post grade. HUD is drawn by an independent later pass.
    vec3 value=max(color,vec3(0))*exp2(params.film_extra.y);
    float lum=dot(value,vec3(.2126,.7152,.0722));
    value=mix(vec3(lum),value,params.film.w);
    value=(value-vec3(.5))*params.film_extra.x+vec3(.5);
    if(params.film.y>0.) {
        vec2 centered=uv-vec2(.5);
        centered.x*=params.viewport.x/max(params.viewport.y,1.);
        value*=1.-params.film.y*smoothstep(.03,.55,dot(centered,centered));
    }
    if(params.film.x>0.) {
        // Same integer film-grain hash as the D3D12 Filmic compositor.
        uvec2 pixel=uvec2(uv*params.viewport.xy);
        uint seed=(pixel.x*0x9e3779b9u)^(pixel.y*0x85ebca6bu)^
                  (uint(params.film_extra.w)*0xc2b2ae35u);
        seed^=seed>>16; seed*=0x7feb352du;
        seed^=seed>>15; seed*=0x846ca68bu; seed^=seed>>16;
        float noise=float(seed&0x00ffffffu)*(1.0/16777216.0)-.5;
        value+=noise*params.film.x;
    }
    return clamp(value,vec3(0),vec3(1));
}

 // Short, opt-in screen-space contact shadow for the directional sun.
 // Only geometry visible in g_depth can occlude; this is NOT a shadow map.
 // Projection matches reconstruct_world() exactly (Vulkan top-left UV).
 float sun_contact_visibility(vec3 world,vec3 normal,vec3 sun) {
     if(dot(normal,sun)<=.01)return 1.;
     float cy=cos(params.camera.w),sy=sin(params.camera.w);
     float cp=cos(params.projection.x),sp=sin(params.projection.x);
     float near_clip=params.projection.y,far_clip=params.projection.z;
     float inv_aspect=params.viewport.y/max(params.viewport.x,1.);
     for(int i=0;i<8;++i) {
         float distance_along_sun=.12+float(i)*.22;
         vec3 probe=world+normal*.045+sun*distance_along_sun;
         vec3 delta=probe-params.camera.xyz;
         float forward=delta.x*sy+delta.z*cy;
         float eye_depth=forward*cp+delta.y*sp;
         if(eye_depth<=near_clip)break;
         float horizontal=delta.x*cy-delta.z*sy;
         float vertical=delta.y*cp-forward*sp;
         vec2 uv=vec2(.5+.5*horizontal*params.projection.w*
                         inv_aspect/eye_depth,
                      .5-.5*vertical*params.projection.w/eye_depth);
         if(any(lessThan(uv,vec2(0.)))||
            any(greaterThanEqual(uv,vec2(1.))))break;
         ivec2 sample_pixel=ivec2(uv*params.viewport.xy);
         float sampled_depth=texelFetch(g_depth,sample_pixel,0).r;
         if(sampled_depth>=.99999)continue;
         float surface_depth=near_clip*far_clip/
             max(1e-5,far_clip-sampled_depth*(far_clip-near_clip));
         float separation=eye_depth-surface_depth;
         // Thickness check suppresses false shadows from distant surfaces;
         // normal offset and minimum gap suppress self-shadow acne.
         if(separation>.055 && separation<.30)
             return mix(.20,.60,float(i)/7.);
     }
     return 1.;
 }

#ifdef NS_CSM
#include "shadow_pcss_filter.glsl"
float sample_csm_layer(vec3 world,vec3 N,vec3 sun,uint cascade) {
    vec4 clip=shadow_data.light_vp[cascade]*vec4(world+N*.035,1.);
    vec3 q=clip.xyz/max(1.e-6,abs(clip.w));
    vec2 uv=q.xy*.5+.5;
    if(any(lessThan(uv,vec2(0.)))||
       any(greaterThanEqual(uv,vec2(1.)))||
       q.z<=0.||q.z>=1.)return 1.;
    float bias=max(.0005,.0015*(1.-max(0.,dot(N,sun))));
    return ns_shadow_pcss(directional_shadow,uv,int(cascade),q.z,bias,
                          shadow_data.light_vp[cascade],
                          shadow_data.pcss_filter,shadow_data.pcss_cascade_lod.x);
}
float csm_visibility(vec3 world,vec3 N,vec3 sun) {
    if(shadow_data.pcss_cascade_lod.y>.5)return 1.;
    vec3 fwd=vec3(sin(params.camera.w)*cos(params.projection.x),
                  sin(params.projection.x),
                  cos(params.camera.w)*cos(params.projection.x));
    float distance=dot(world-params.camera.xyz,fwd);
    if(distance<0.||distance>shadow_data.cascade_splits.z)return 1.;
    uint cascade=distance<shadow_data.cascade_splits.x?0u:
                 (distance<shadow_data.cascade_splits.y?1u:2u);
    float visibility=sample_csm_layer(world,N,sun,cascade);
    if(cascade<2u) {
        float end_depth=cascade==0u?shadow_data.cascade_splits.x:
                                     shadow_data.cascade_splits.y;
        float start_depth=cascade==0u?0.:
            shadow_data.cascade_splits.x;
        float blend_width=max(.01,
            (end_depth-start_depth)*shadow_data.cascade_splits.w);
        float transition=clamp((distance-(end_depth-blend_width))/
                                  blend_width,0.,1.);
        if(transition>0.)
            visibility=mix(visibility,
                sample_csm_layer(world,N,sun,cascade+1u),transition);
    }
    return visibility;
}
#endif

// Same bounded directional irradiance kernel as the HLSL resolve.
#ifdef NS_GBUFFER_V2
vec3 ns_skin_diffusion(ivec2 pixel,float depth,vec3 world,vec3 n,vec3 l){
    float nl=saturate(dot(n,l));
    vec3 sum=vec3(nl),weight=vec3(1.);
    float pixel_m=max(length(reconstruct_world(depth,vec2(pixel)+vec2(1.5,.5))-world),.0001);
    int radius=int(clamp(.004/pixel_m,1.,8.)+.5);
    const ivec2 offsets[8]=ivec2[8](ivec2(1,0),ivec2(-1,0),ivec2(0,1),ivec2(0,-1),
                                   ivec2(1,1),ivec2(-1,1),ivec2(1,-1),ivec2(-1,-1));
    for(int i=0;i<8;++i){
        ivec2 q=pixel+offsets[i]*radius;
        if(any(lessThan(q,ivec2(0)))||any(greaterThanEqual(q,ivec2(params.viewport.xy))))continue;
        if(int(texelFetch(g_auxiliary,q,0).w*255.+.5)!=3)continue;
        if(texelFetch(g_albedo,q,0).a<.5)continue;
        vec4 nr=texelFetch(g_normal,q,0);
        if(nr.w<=0.||dot(nr.xyz,nr.xyz)<.1)continue;
        vec3 nn=normalize(nr.xyz);
        float similarity=dot(nn,n);
        if(similarity<.65)continue;
        float d=texelFetch(g_depth,q,0).r;
        vec3 delta=reconstruct_world(d,vec2(q)+.5)-world;
        float dist2=dot(delta,delta);
        if(dist2>.0001||abs(dot(delta,n))>.003)continue;
        vec3 w=exp(-dist2*vec3(40816.33,173010.38,781250.0))*smoothstep(.65,.95,similarity);
        sum+=w*saturate(dot(nn,l));weight+=w;
    }
    return sum/weight;
}
#endif

void main() {
    ivec2 pixel=ivec2(gl_FragCoord.xy);
    vec4 base=texelFetch(g_albedo,pixel,0);
    vec4 nr=texelFetch(g_normal,pixel,0);
    vec4 surface=texelFetch(g_surface,pixel,0);
    vec4 auxiliary=vec4(1.,0.,0.,0.);
#ifdef NS_GBUFFER_V2
    auxiliary=texelFetch(g_auxiliary,pixel,0);
#endif
    float depth=texelFetch(g_depth,pixel,0).r;
    int diagnostic=int(params.mode.x+.5);
    // D3D12 clips uncovered GBuffer pixels and preserves the already
    // cleared sky background for every debug view except Coverage.
    // Vulkan must not draw black over uncovered pixels in debug modes.
    if(diagnostic==8){out_color=vec4(vec3(base.a),1);return;}
    if(base.a<.5){
#ifdef NS_HDR_LINEAR
        out_color=vec4(max(params.sky.rgb,vec3(0.)),1.);
#else
        out_color=vec4(apply_filmic_look(params.sky.rgb,
                       gl_FragCoord.xy*params.viewport.zw),1);
#endif
        return;
    }
    if(diagnostic==1){out_color=vec4(base.rgb,1);return;}
    if(diagnostic==2){
        out_color=vec4(base.a>.5?normalize(nr.xyz)*.5+.5:vec3(0),1);return;
    }
    if(diagnostic==3){out_color=vec4(abs(nr.a));return;}
    if(diagnostic==4){out_color=vec4(surface.a);return;}
    if(diagnostic==5){out_color=vec4(surface.rgb,1);return;}
    if(diagnostic==6){
        float distance=params.projection.y*params.projection.z/
            max(1e-5,params.projection.z-depth*
                (params.projection.z-params.projection.y));
        out_color=vec4(vec3(pow(clamp(distance/params.projection.z,0.,1.),.25)),1);
        return;
    }
    if(diagnostic==15) {
        // GPU visualizer for CPU/GPU tiled-light candidate counts. Overflow
        // tiles are magenta, empty tiles are dark blue.
        uint columns=max(1u,uint(params.mode.y+.5));
        uint rows=max(1u,uint(params.mode.w+.5));
        uint tile_size=max(1u,uint(params.mode.z+.5));
        uvec2 tile=min(uvec2(gl_FragCoord.xy)/tile_size,
                       uvec2(columns-1u,rows-1u));
        uint stored=tiled.indices[(tile.y*columns+tile.x)*65u];
        float occupancy=clamp(float(min(stored,64u))/64.,0.,1.);
        vec3 heat=mix(vec3(.025,.08,.22),vec3(.12,.90,.16),
                      smoothstep(0.,.45,occupancy));
        heat=mix(heat,vec3(1.,.24,.03),
                 smoothstep(.4,1.,occupancy));
        if(stored==0xffffffffu)heat=vec3(1.,0.,1.);
        out_color=vec4(heat,1.);return;
    }
    if(diagnostic==9){out_color=vec4(vec3(auxiliary.r),1);return;}
    if(diagnostic==10){out_color=vec4(vec3(auxiliary.g),1);return;}
    if(diagnostic==11){out_color=vec4(vec3(auxiliary.b),1);return;}
    if(nr.a<0.){
#ifdef NS_HDR_LINEAR
        out_color=vec4(max(base.rgb+surface.rgb,vec3(0.)),1.);
#else
        out_color=vec4(encode_material_srgb(apply_filmic_look(
            clamp(base.rgb+surface.rgb,0.,1.),
            gl_FragCoord.xy*params.viewport.zw)),1.);
#endif
        return;
    }
    vec3 world=reconstruct_world(depth,gl_FragCoord.xy);
    if(diagnostic==16) {
#ifdef NS_CSM
        vec3 forward=vec3(sin(params.camera.w)*cos(params.projection.x),
                          sin(params.projection.x),
                          cos(params.camera.w)*cos(params.projection.x));
        float distance=dot(world-params.camera.xyz,forward);
        vec3 cascade=distance<shadow_data.cascade_splits.x?
                     vec3(.15,.65,1.):
                     (distance<shadow_data.cascade_splits.y?
                      vec3(.25,1.,.25):
                      (distance<shadow_data.cascade_splits.z?
                       vec3(1.,.62,.1):vec3(.12)));
        out_color=vec4(cascade,1.);
#else
        out_color=vec4(0.,0.,0.,1.);
#endif
        return;
    }
    vec3 N=normalize(nr.xyz);
    vec3 V=normalize(params.camera.xyz-world);
    float roughness=clamp(nr.a,.055,1.);
    float metallic=saturate(surface.a);
    // Bounded 8-tap world-space SSAO. Ambient-only modulation avoids
    // incorrectly darkening direct lights and emissive materials.
    float ambient_occlusion=1.0;
#ifdef NS_SSAO_HALF
    if(params.ao.x>0.5 || diagnostic==7) {
        // Five-tap depth/normal bilateral reconstruction from half-res AO.
        // Rejects contributions across disocclusions instead of blurring
        // the silhouettes of foreground geometry into the background.
        ivec2 ao_extent=textureSize(g_half_ssao,0);
        ivec2 origin=clamp(pixel/2,ivec2(0),ao_extent-1);
        const ivec2 offsets[5]=ivec2[5](
            ivec2(0,0),ivec2(-1,0),ivec2(1,0),
            ivec2(0,-1),ivec2(0,1));
        float near_clip=params.projection.y,far_clip=params.projection.z;
        float world_z=near_clip*far_clip/
            max(1e-5,far_clip-depth*(far_clip-near_clip));
        float weighted=0.,total=0.;
        for(int i=0;i<5;++i) {
            ivec2 ao_pixel=clamp(origin+offsets[i],
                                 ivec2(0),ao_extent-1);
            vec2 data=texelFetch(g_half_ssao,ao_pixel,0).rg;
            float sample_z=near_clip*far_clip/
                max(1e-5,far_clip-data.g*(far_clip-near_clip));
            ivec2 source=clamp(ao_pixel*2+ivec2(1),
                               ivec2(0),ivec2(params.viewport.xy)-1);
            vec3 source_normal=texelFetch(g_normal,source,0).xyz;
            float normal_sq=dot(source_normal,source_normal);
            float normal_cos=normal_sq>1e-6?
                max(0.,dot(N,source_normal*inversesqrt(normal_sq))):0.;
            float normal_pow2=normal_cos*normal_cos;
            float normal_pow4=normal_pow2*normal_pow2;
            float normal_weight=normal_pow4*normal_pow4;
            float depth_weight=exp2(-abs(sample_z-world_z)*4.);
            float spatial_weight=i==0?1.:.60;
            float weight=normal_weight*depth_weight*spatial_weight;
            weighted+=data.r*weight;total+=weight;
        }
        ambient_occlusion=total>1e-5?clamp(weighted/total,0.,1.):1.;
    }
#else
    if(params.ao.x>0.5 || diagnostic==7) {
        const ivec2 taps[8]=ivec2[8](
            ivec2(-3,-1),ivec2(3,1),ivec2(-1,3),ivec2(1,-3),
            ivec2(-5,-4),ivec2(5,4),ivec2(-4,5),ivec2(4,-5));
        float occluded=0.0;
        for(int i=0;i<8;++i) {
            ivec2 nearby=clamp(pixel+taps[i],ivec2(0),
                               ivec2(params.viewport.xy)-ivec2(1));
            float nearby_depth=texelFetch(g_depth,nearby,0).r;
            if(nearby_depth>=0.99999)continue;
            vec3 delta=reconstruct_world(nearby_depth,vec2(nearby)+vec2(.5))-world;
            float distance_to_sample=length(delta);
            if(distance_to_sample>1e-5 &&
               distance_to_sample<params.ao.y) {
                float angle=max(0.,dot(N,delta/distance_to_sample)-params.ao.w);
                occluded+=angle*(1.-distance_to_sample/params.ao.y);
            }
        }
        ambient_occlusion=clamp(1.-occluded*params.ao.z*.125,0.,1.);
    }
#endif
    if(diagnostic==7){out_color=vec4(vec3(ambient_occlusion),1);return;}
    // Directional sunlight remains active when local light sources exist.
    // Contact shadows only modulate direct sun, not ambient or emission.
    vec3 sun_direction=weather.sun.xyz;
    float daylight=weather.sun.w;
    int count=clamp(int(lighting.source_count.x),0,lighting.sources.length());
    int primary_sun=int(lighting.source_count.y+.5)-1;
    if(primary_sun<0||primary_sun>=count)primary_sun=-1;
    float sun_visibility=1.;
#ifdef NS_CSM
    if(daylight>0. && dot(N,sun_direction)>0.001)
        sun_visibility=csm_visibility(world,N,sun_direction);
#endif
    if(daylight>0. && (mod(floor(params.film_extra.z),2.)>.5 || diagnostic==12))
        sun_visibility*=sun_contact_visibility(world,N,sun_direction);
    if(dot(N,sun_direction)>0.001 && daylight>0.0)
        sun_visibility*=weather_cloud_visibility(world,sun_direction);
    if(diagnostic==13){out_color=vec4(vec3(sun_visibility),1.);return;}
    if(diagnostic==12){
        out_color=vec4(vec3(sun_visibility),1.);
        return;
    }
    float sky_on=mod(floor(params.film_extra.z/4.),2.)>.5?1.:0.;
    float direct_on=mod(floor(params.film_extra.z/8.),2.)>.5?1.:0.;
    float fallback_ambient=lighting.source_count.z>.5?0.:.13;
    vec3 sun_radiance=vec3(2.1*daylight);
    if(primary_sun>=0) {
        GpuLight src=lighting.sources[primary_sun];
        // The source already carries Sky time-of-day intensity and color.
        sun_radiance=src.color_intensity.rgb*src.color_intensity.w;
    }
    sun_radiance*=direct_on;
    vec3 lit=base.rgb*(fallback_ambient*sky_on*ambient_occlusion*clamp(auxiliary.r,0.,1.))+surface.rgb;
    lit+=brdf(base.rgb,N,V,sun_direction,roughness,metallic,auxiliary.w)*
         (sun_radiance*sun_visibility);
#ifdef NS_GBUFFER_V2
    float center_nl=saturate(dot(N,sun_direction));
    if(int(auxiliary.w*255.+.5)==3 && center_nl>.001 && sun_visibility>0. && daylight>0. && direct_on>0.){
        vec3 hv=sun_direction+V;
        float vh=dot(hv,hv)>1.e-10?saturate(dot(V,normalize(hv))):0.;
        vec3 f0=mix(vec3(.04),base.rgb,metallic);
        vec3 fresnel=f0+(vec3(1.)-f0)*pow(1.-vh,5.);
        vec3 diffuse=(vec3(1.)-fresnel)*(1.-metallic)*base.rgb/PI;
        vec3 filtered=ns_skin_diffusion(pixel,depth,world,N,sun_direction);
        lit+=diffuse*(filtered-center_nl)*(1.+vec3(.20,.10,.045)*(1.-center_nl))*
             (sun_radiance*sun_visibility);
    }
#endif
    if(count>0) {
        uint columns=max(1u,uint(params.mode.y+.5));
        uint rows=max(1u,uint(params.mode.w+.5));
        uint tile_size=max(1u,uint(params.mode.z+.5));
        uvec2 tile=min(uvec2(gl_FragCoord.xy)/tile_size,
                       uvec2(columns-1u,rows-1u));
        uint offset=(tile.y*columns+tile.x)*65u;
        uint stored=tiled.indices[offset];
        bool fallback=stored==0xffffffffu;
        int candidates=fallback?count:min(count,int(stored));
        for(int i=0;i<candidates;++i) {
            uint index=fallback?uint(i):tiled.indices[offset+1u+uint(i)];
            if(index>=uint(count))continue;
            if(primary_sun>=0 && index==uint(primary_sun))continue;
            GpuLight src=lighting.sources[index];
            float kind=src.direction_cone.w;
            if(kind<=-2.5) {
                lit+=base.rgb*src.color_intensity.rgb*
                    src.color_intensity.w*ambient_occlusion*clamp(auxiliary.r,0.,1.);
                continue;
            }
            vec3 L;
            float attenuation=1.;
            if(kind<=-1.5) {
                L=normalize(-src.direction_cone.xyz);
            } else {
                vec3 d=src.position_range.xyz-world;
                float distance=length(d);
                if(distance<.0001||distance>=src.position_range.w)continue;
                L=d/distance;
                float radial=saturate(1.-distance/src.position_range.w);
                attenuation=radial*radial;
            }
            if(kind>=0.) {
                float cone=dot(normalize(src.direction_cone.xyz),-L);
                attenuation*=smoothstep(src.direction_cone.w,
                    min(1.,src.direction_cone.w+.1),cone);
            }
            lit+=brdf(base.rgb,N,V,L,roughness,metallic,auxiliary.w)*
                src.color_intensity.rgb*src.color_intensity.w*attenuation;
        }
    }
    vec3 linear_color=max(lit+(mod(floor(params.film_extra.z/2.),2.)>.5?1.:0.)*
                   clamp(auxiliary.g,0.,1.)*.08*
                  pow(1.-clamp(dot(N,V),0.,1.),5.)+
                  clamp(auxiliary.b,0.,1.)*base.rgb*.06*
                  pow(1.-clamp(dot(N,V),0.,1.),5.),vec3(0.));
    // Scene-depth atmospheric perspective: same approximation, color and
    // height-falloff constants as D3D12. No extra texture samples.
    if(params.sky.w>0.) {
        float dist=length(world-params.camera.xyz);
        // Exact exponential-height fog ray integral, D3D12-parity.
        float yDelta=clamp(-.025*(world.y-params.camera.y),-8.,8.);
        float ratio=abs(yDelta)<.001?
            (1.+.5*yDelta+yDelta*yDelta/6.):
            (exp(yDelta)-1.)/yDelta;
        float extinction=min(20.,params.sky.w*dist*
            clamp(exp(clamp(-.025*params.camera.y,-8.,8.))*ratio,.01,8.));
        float haze=min(.96,1.-exp(-extinction));
        linear_color=mix(linear_color,vec3(.23,.315,.395),haze);
    }
#ifdef NS_HDR_LINEAR
    out_color=vec4(linear_color,1.);
#else
    out_color=vec4(encode_material_srgb(apply_filmic_look(
        clamp(linear_color,0.,1.),
        gl_FragCoord.xy*params.viewport.zw)),1.);
#endif
}
