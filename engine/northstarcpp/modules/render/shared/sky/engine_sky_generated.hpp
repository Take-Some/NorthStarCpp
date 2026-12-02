// AUTO-GENERATED. DO NOT EDIT. Edit sharedAssets/shaders/sky/ instead.
#pragma once
namespace northstarcpp::shaders {
// atmosphere.hlsl SHA-256 e8fda060b6c93571562fe8bf256f42cf93085974daa36637cadceb510f85961b
inline constexpr char sky_atmosphere_hlsl[] = R"NS_SKY_SHADER(// NorthStar Engine Sky (D3D12) вЂ” per-pixel atmospheric single scattering
// and altitude-bounded 3D volumetric cloud ray marching.
// Canonical global shader: sharedAssets/shaders/sky/atmosphere.hlsl.
// Units: kilometres. Planet model: Earth-like spherical atmosphere.
// GPU simulation and camera layout follows NorthStarGpuSkyUniforms.
cbuffer Camera : register(b0) { row_major float4x4 view_projection; };
cbuffer SkyTint : register(b1) {
    float4 sky_tint;
    float4 sky_sun;
    float4 sky_moon;
    float4 sky_atmo;  // daylight, haze, sun intensity, moon intensity
    float4 sky_cloud; // coverage, speed, cloud animation phase, moon illumination
    float4 sky_flags; // enabled, sun, moon, clouds
    float4 sky_camera_world; // actual camera origin, game-world metres
    float4 sky_camera_view;  // yaw, pitch, vertical FOV radians, aspect
    float4 sky_wind;         // integrated X/Z km, current m/s, gust strength
    float4 sky_layer_geometry[3]; // baseKm, topKm, coverage, density
    float4 sky_layer_flow[3];     // windX, windZ, scattering, enabled
    float4 sky_celestial;         // sine/cosine of latitude, sidereal angle, star density
    float4 sky_lightning_origin; // legacy primary source
    float4 sky_spatial_meta;
    float4 sky_spatial_geometry[256];
    float4 sky_spatial_weather[256];
    float4 sky_lightning_sources[256];
};
Texture2D sky_texture : register(t0); // static cloud weather/flow field
SamplerState sky_sampler : register(s0);
struct SkyVertex { float3 position : POSITION; float2 uv : TEXCOORD0; };
struct SkyPixel { float4 position : SV_Position; float2 uv : TEXCOORD0; };
static const float NS_PI=3.14159265359;
static const float NS_PLANET_R=6360.0;
static const float NS_ATMOS_TOP=6460.0;
static const float3 NS_BETA_R=float3(.005802,.013558,.033100);
static const float3 NS_BETA_O3=float3(.000650,.001881,.000085);

// Backward-compatible geometry skydome pipeline (POSITION + TEXCOORD).
SkyPixel sky_vertex_main(SkyVertex v) {
    SkyPixel p;
    p.position=mul(float4(v.position*100.0,1.0),view_projection);
    p.uv=v.uv;
    return p;
}
// Root GPU sky uses a separate shader without vertex-buffer input semantics.
SkyPixel sky_fullscreen_vertex_main(uint vertex_id:SV_VertexID) {
    SkyPixel p;
    uint c=vertex_id%6u;
    float2 corner=c==0u?float2(-1.,-1.):
                  c==1u?float2(-1., 1.):
                  c==2u?float2( 1.,-1.):
                  c==3u?float2( 1.,-1.):
                  c==4u?float2(-1., 1.):float2(1.,1.);
    p.position=float4(corner,.9999,1.);
    p.uv=float2(corner.x*.5+.5,.5-corner.y*.5);
    return p;
}
float ns_hash3(float3 p) {
    p=frac(p*.1031);
    p+=dot(p,p.yzx+33.33);
    return frac((p.x+p.y)*p.z);
}
float ns_noise3(float3 p) {
    float3 i=floor(p),f=frac(p);
    f=f*f*(3.0-2.0*f);
    float n000=ns_hash3(i);
    float n100=ns_hash3(i+float3(1,0,0));
    float n010=ns_hash3(i+float3(0,1,0));
    float n110=ns_hash3(i+float3(1,1,0));
    float n001=ns_hash3(i+float3(0,0,1));
    float n101=ns_hash3(i+float3(1,0,1));
    float n011=ns_hash3(i+float3(0,1,1));
    float n111=ns_hash3(i+float3(1,1,1));
    return lerp(lerp(lerp(n000,n100,f.x),lerp(n010,n110,f.x),f.y),
                lerp(lerp(n001,n101,f.x),lerp(n011,n111,f.x),f.y),f.z);
}
// Distances are in km. eye_height is relative to the local ground datum.
float2 ns_sphere_interval(float eye_height,float3 ray,float layer_height) {
    float b=(NS_PLANET_R+eye_height)*ray.y;
    float c=(eye_height-layer_height)*(2.0*NS_PLANET_R+eye_height+layer_height);
    float d=b*b-c;
    if(d<0.0)return float2(1.0,-1.0);
    float root=sqrt(d);
    // Compute the smaller-magnitude root without subtracting nearly equal values.
    float q=-b-(b>=0.0?root:-root);
    float alternate=abs(q)>1.e-6?c/q:0.0;
    return float2(min(q,alternate),max(q,alternate));
}
float ns_altitude(float3 from_ground) {
    float y=from_ground.y;
    return (2.0*NS_PLANET_R*y+dot(from_ground,from_ground))/
        (length(from_ground+float3(0.0,NS_PLANET_R,0.0))+NS_PLANET_R);
}
float3 ns_horizon_color(float3 viewdir, float3 sun) {
    float3 base_color = lerp(float3(.055,.075,.11), float3(.23,.315,.395), saturate(sky_atmo.x));
    float twilight = smoothstep(-.18, -.04, sun.y) * (1.0 - smoothstep(.03, .29, sun.y));
    float sunward = smoothstep(-.25, .90, dot(viewdir.xz, sun.xz));
    float near_horizon = 1.0 - smoothstep(.08, .52, abs(viewdir.y));
    return lerp(base_color, float3(.64,.29,.16),
               twilight * sunward * near_horizon * saturate(sky_atmo.z));
}
float ns_air_mass(float cosine) {
    // Smoothed air mass near the horizon; avoids a 1/cos(theta) singularity.
    return rcp(max(.055,cosine+.13*exp(-max(cosine,0.0)*13.0)));
}
float ns_mie_phase(float mu,float g) {
    float gg=g*g;
    return (1.0-gg)/(4.0*NS_PI*pow(max(.035,1.0+gg-2.0*g*mu),1.5));
}
float3 ns_atmosphere(float3 viewdir,float3 sun,out float3 solar_disc) {
    solar_disc=float3(0.,0.,0.);
    float eye_height=clamp(sky_camera_world.y*.001,.001,95.0);
    float3 eye=float3(0.0,eye_height,0.0);
    float3 horizon_color=ns_horizon_color(viewdir, sun);
    float above=smoothstep(-.015,.105,viewdir.y);
    float below=1.0-smoothstep(-.38,-.06,viewdir.y);
    float3 lower=horizon_color*lerp(1.0,.56,below);
    if(above<=0.0)return lower;
    float3 scatter_dir=normalize(float3(viewdir.x,max(.015,viewdir.y),viewdir.z));
    // Cap the numerical integration length where optical depth is saturated.
    float top=min(480.0,ns_sphere_interval(eye_height,scatter_dir,
        NS_ATMOS_TOP-NS_PLANET_R).y);
    float3 accumulated=0.0;
    float3 view_transmittance=1.0;
    float mu=clamp(dot(viewdir,sun),-1.0,1.0);
    float phase_r=3.0*(1.0+mu*mu)/(16.0*NS_PI);
    float phase_m=ns_mie_phase(mu,.76);
    float haze=saturate(sky_atmo.y);
    float beta_m=.003996*(1.0+2.2*haze);
    const int VIEW_STEPS=8;
    [unroll]for(int i=0;i<VIEW_STEPS;++i) {
        // Quadratic spacing is essential at the horizon: the dense atmosphere
        // near the camera receives finer integration steps than empty space.
        float a=float(i)/float(VIEW_STEPS);
        float b=float(i+1)/float(VIEW_STEPS);
        float t0=top*a*a;
        float t1=top*b*b;
        float ds=t1-t0;
        float3 pos=eye+scatter_dir*(.5*(t0+t1));
        float h=max(0.0,ns_altitude(pos));
        float rho_r=exp(-h/8.0);
        float rho_m=exp(-h/1.2);
        float rho_o=exp(-max(0.0,h-23.0)*.07)*
                    smoothstep(8.0,20.0,h)*(1.0-smoothstep(40.0,65.0,h));
        float3 extinction=NS_BETA_R*rho_r+beta_m*rho_m+
                          NS_BETA_O3*rho_o;
        float sun_mu=dot(normalize(pos+float3(0.0,NS_PLANET_R,0.0)),sun);
        float solar_visibility=smoothstep(-.085,.015,sun_mu);
        float optical_sun=ns_air_mass(sun_mu);
        float3 sun_trans=exp(-(NS_BETA_R*(8.0*rho_r)+
                    beta_m*(1.2*rho_m)+NS_BETA_O3*(13.0*rho_o))*optical_sun);
        float3 scatter=NS_BETA_R*(rho_r*phase_r)+
                       float3(beta_m*rho_m*phase_m,
                              beta_m*rho_m*phase_m,
                              beta_m*rho_m*phase_m);
        float3 interval=exp(-extinction*ds);
        float3 source=scatter*sun_trans*solar_visibility*max(0.0,sky_atmo.z)*14.0;
        accumulated+=view_transmittance*source*
                     (1.0-interval)/max(extinction,float3(.00001,.00001,.00001));
        view_transmittance*=interval;
    }
    float3 night=float3(.0022,.0030,.0080)*
        (1.0+2.0*pow(1.0-abs(viewdir.y),4.0));
    float3 color=accumulated+view_transmittance*night*
        (1.0-saturate(sky_atmo.x));
    if(sky_flags.y>.5 && sky_sun.y>-.06) {
        float disc=smoothstep(.999985,.999990,mu);
        float3 radiance=float3(18.0,16.4,13.5)*max(0.0,sky_atmo.z);
        float3 eye_trans=exp(-(NS_BETA_R*8.0+
            beta_m*1.2+NS_BETA_O3*13.0)*ns_air_mass(sun.y));
        solar_disc=radiance*disc*eye_trans*smoothstep(0.0,.02,viewdir.y)*smoothstep(-.06,.02,sun.y);
    }
    float horizon=1.0-smoothstep(.04,.36,viewdir.y);
    float horizon_blend=(.12+.32*haze)*horizon;
    color=lerp(color,horizon_color,horizon_blend);
    solar_disc*=above*(1.0-horizon_blend);
    return lerp(lower,max(color,float3(0.0,0.0,0.0)),above);
}
// Three-dimensional Worley F1 with wrapped cellular neighbourhood.
// Evaluated only in the primary march (not every secondary light probe).
float ns_worley3(float3 p) {
    float3 base=floor(p), local=frac(p);
    float nearest=10.0;
    [unroll]for(int z=-1;z<=1;++z)
    [unroll]for(int y=-1;y<=1;++y)
    [unroll]for(int x=-1;x<=1;++x) {
        float3 offset=float3(x,y,z);
        float id=ns_hash3(base+offset);
        float3 feature=frac(float3(id,id*1.6180339,id*2.41421356)*
                              float3(1.0,1.3,1.7));
        float3 d=offset+feature-local;
        nearest=min(nearest,dot(d,d));
    }
    return sqrt(nearest);
}
// Band wind is expressed in the frame of the prevailing wind: downstream, right.
float2 ns_cloud_displacement(float2 coefficients) {
    float2 prevailing=sky_wind.xy;
    return prevailing*coefficients.x+
        float2(prevailing.y,-prevailing.x)*coefficients.y;
}

// Shared analytic field: evaluate the same smooth elliptic cells and
// moving fronts as SkyAtmosphereFrame::at, in absolute world XZ kilometres.
float4 ns_spatial_weather(float2 world) {
    float3 total=float3(0.,0.,0.);
    float weight=0.,remaining=1.;
    for(int k=0;k<int(sky_spatial_meta.x);++k) {
        float4 g=sky_spatial_geometry[k],w=sky_spatial_weather[k];
        float2 d=(world-g.xy)*g.zw;
        float q=w.w<0.?(.5-.5*(d.x+d.y)):(1.-length(d));
        q=saturate(q);q=q*q*(3.-2.*q);
        float a=q*abs(w.w);
        total+=a*w.xyz;weight+=a;remaining*=1.-a;
    }
    return float4(total/max(weight,1.e-6),1.-remaining);
}
// Integrate a distant precipitation curtain below the default cloud layer.
// Exact horizontal ellipse entry/exit prevents small cells vanishing between
// sparse ray steps. This is sky extinction, not foreground particle rain.
float ns_rain_curtain(float3 ray) {
    if(sky_spatial_meta.x<.5 || sky_flags.w<.5)return 1.;
    float eye=saturate(sky_camera_world.y*.001/95.)*95.;
    float lo=0.,hi=100.;
    if(abs(ray.y)<1.e-5) {
        if(eye>1.65)return 1.;
    }else {
        float a=-eye/ray.y,b=(1.65-eye)/ray.y;
        lo=max(lo,min(a,b));hi=min(hi,max(a,b));
    }
    if(hi<=lo)return 1.;
    float2 world=sky_camera_world.xz*.001;
    float tau=0.;
    for(int k=0;k<int(sky_spatial_meta.x);++k) {
        float4 g=sky_spatial_geometry[k],w=sky_spatial_weather[k];
        if(w.z<=.001)continue;
        float2 o=(world-g.xy)*g.zw,d=ray.xz*g.zw;
        float first=lo,last=hi;
        if(w.w>=0.) {
            float aa=dot(d,d),bb=dot(o,d),cc=dot(o,o)-1.;
            if(aa<1.e-10){if(cc>=0.)continue;}
            else {
                float discr=bb*bb-aa*cc;
                if(discr<=0.)continue;
                float root=sqrt(discr);
                first=max(first,(-bb-root)/aa);last=min(last,(-bb+root)/aa);
            }
        }
        if(last<=first)continue;
        float integral=0.;
        for(int j=0;j<4;++j) {
            float t=first+(last-first)*(float(j)+.5)*.25;
            float2 d0=o+d*t;
            float q=w.w<0.?(.5-.5*(d0.x+d0.y)):(1.-length(d0));
            q=saturate(q);integral+=q*q*(3.-2.*q);
        }
        tau+=.80*w.z*abs(w.w)*integral*(last-first)*.25;
    }
    return exp(-min(tau,16.));
}
float ns_low_cloud_density(float2 world,float height,float coverage,
                           bool authored,bool detailed,float lod,float4 local) {
    if(authored && (height<=sky_layer_geometry[0].x || height>=sky_layer_geometry[0].y))
        return 0.0;
    coverage=lerp(authored?sky_layer_geometry[0].z:coverage,local.x,local.w);
    float convection=lerp(sky_spatial_meta.x>.5?sky_spatial_meta.w:saturate(sky_camera_world.w),local.y,local.w);
    // High coverage in stable air builds a sheet. Strong convection retains
    // taller, separate cells under the same large-scale weather field.
    float deck=smoothstep(.56,.90,coverage)*(1.0-.84*convection);
    float2 displacement=ns_cloud_displacement(authored?sky_layer_flow[0].xy:float2(1.0,0.0));
    world-=displacement;
    float4 weather=sky_texture.SampleLevel(sky_sampler,frac(world*.0105),0);
    float local_coverage=saturate(coverage*lerp(.55+.80*weather.r,.88+.26*weather.r,deck));
    if(local_coverage<.004)return 0.0;
    float morphology=lerp(smoothstep(.16,.84,weather.g),1.0,convection*.72);
    float cloud_base=authored?sky_layer_geometry[0].x:lerp(1.80,1.67,morphology);
    float billow_top=lerp(3.30,4.90,max(weather.g,convection*.86));
    float cloud_top=authored?sky_layer_geometry[0].y:lerp(billow_top,2.88,deck);
    float thickness=cloud_top-cloud_base;
    float vertical=smoothstep(cloud_base,cloud_base+min(.26,thickness*.4),height)*
        (1.0-smoothstep(cloud_top-min(.68,thickness*.4),cloud_top,height));
    if(vertical<.001)return 0.0;
    float height_fraction=saturate((height-cloud_base)/thickness);
    // The upper mass moves faster in the prevailing wind frame. Integrated
    // displacement keeps deformation continuous when wind speed changes and
    // freezes every scale together when the simulation clock is paused.
    float shear=height_fraction*(.10+.14*convection);
    float2 advected=world-displacement*shear;
    float3 cell=float3(advected.x*.36,height*.68,advected.y*.36);
    float broad=ns_noise3(cell*.49);
    float billow=lerp(ns_noise3(cell),broad,lod*.8);
    float shape=lerp(.77*billow+.23*broad,.54*billow+.46*broad,morphology);
    shape=lerp(shape,.36*billow+.64*broad,deck);
    float threshold=lerp(.78,lerp(.29,.36,deck),local_coverage);
    // Cumulus columns narrow towards their tops; stable overcast keeps its
    // broad sheet. This changes the silhouette, not just the layer opacity.
    threshold+=.11*smoothstep(.55,1.0,height_fraction)*(1.0-.75*deck)*(1.0-.40*convection);
    float storm_core=smoothstep(.06,.68,local.w)*smoothstep(.55,.96,local.x)*
        smoothstep(.30,.85,local.y);
    // The spatial moisture/convection field sets the large-scale mass.
    // Noise still sculpts the billows and their boundaries.
    if(storm_core>.001)shape=max(shape,threshold-.075+storm_core*(.25+.11*billow));
    if(shape<threshold-.16)return 0.0;
    if(detailed && lod<.82) {
        float cellular=1.0-saturate(ns_worley3(cell*.91)*.87);
        float weight=lerp(.33,.19,deck)*(1.0-smoothstep(.28,.82,lod));
        shape=lerp(shape,cellular,weight);
    }
    float body=max(smoothstep(threshold-.075,threshold+.15,shape),
                   storm_core*(.76+.24*billow));
    if(detailed && lod<.72 && body>.005) {
        // Small eddies drift separately from the broad mass without another
        // noise octave or a wall-clock phase that would move a paused sky.
        float3 detail=cell*3.2+float3(8.3,3.7,5.2)-
            float3(displacement.x,0.0,displacement.y)*.11;
        float erosion=.68*ns_noise3(detail)+.32*ns_noise3(detail*2.57);
        float edge=smoothstep(0.0,.18,body)*(1.0-body);
        body=saturate(body-(1.0-erosion)*lerp(.36,.19,deck)*edge*(.65+.70*height_fraction)*
            (1.0-smoothstep(.18,.72,lod)));
    }
    float optical_density=authored?sky_layer_geometry[0].w:1.0;
    return body*vertical*optical_density*smoothstep(0.0,.15,coverage)*
        lerp(1.0,.66+.34*billow,deck)*(1.+1.45*storm_core);
}

float ns_anvil_cloud_density(float2 world,float height,float coverage,bool authored,float4 local) {
    float base=authored?sky_layer_geometry[2].x:3.45;
    float top=authored?sky_layer_geometry[2].y:4.90;
    if(height<=base || height>=top)return 0.0;
    coverage=lerp(authored?sky_layer_geometry[2].z:coverage,local.x,local.w);
    float thickness=top-base;
    float shelf=smoothstep(base,base+min(.60,thickness*.45),height)*
        (1.0-smoothstep(top-min(.40,thickness*.45),top,height));
    float2 displacement=ns_cloud_displacement(authored?sky_layer_flow[2].xy:float2(.85,-.18));
    world-=displacement;
    float front=sky_texture.SampleLevel(sky_sampler,frac(world*.0105),0).r;
    float local_coverage=saturate(coverage*(.55+.80*front));
    float height_fraction=saturate((height-base)/thickness);
    float2 shelf_world=world-displacement*(.12*height_fraction);
    // The shelf has vertical structure and wind shear instead of extruding
    // one two-dimensional pattern through its entire thickness.
    float shelf_noise=ns_noise3(float3(shelf_world.x*.22,4.1+height_fraction*.8,shelf_world.y*.22));
    float threshold=lerp(.67,.35,local_coverage);
    float strength=authored?sky_layer_geometry[2].w:1.0;
    return lerp(sky_spatial_meta.x>.5?sky_spatial_meta.w:saturate(sky_camera_world.w),local.y,local.w)*strength*shelf*.85*
        smoothstep(threshold,threshold+.23,shelf_noise+.12*front)*
        smoothstep(0.0,.18,coverage);
}

float2 ns_cloud_densities(float3 pos,float coverage,bool authored,bool low_active,
                          bool anvil_active,bool detailed,float lod) {
    float height=ns_altitude(pos);
    float2 world=pos.xz+sky_camera_world.xz*.001;
    float4 local=ns_spatial_weather(world);
    if(sky_spatial_meta.x>.5)coverage=sky_spatial_meta.z;
    // Sample the field upstream of the current point so the pattern follows
    // the integrated world displacement. Each band has its own weather front.
    float2 densities=float2(0.0,0.0);
    if(low_active)
        densities.x=ns_low_cloud_density(world,height,coverage,authored,detailed,lod,local);
    if(anvil_active)
        densities.y=ns_anvil_cloud_density(world,height,coverage,authored,local);
    return densities;
}

float ns_light_optical_depth(float3 pos,float3 sun,float coverage,bool authored,
                              bool low_active,bool anvil_active) {
    const int LIGHT_STEPS=6;
    const float LIGHT_DISTANCE=4.2;
    float tau=0.0;
    [unroll]for(int j=0;j<LIGHT_STEPS;++j) {
        // Concentrate the same six probes near the sample. Uniform probes
        // started 350 m away and missed self-shadowing in thin cloud bands.
        float a=float(j)/float(LIGHT_STEPS),b=float(j+1)/float(LIGHT_STEPS);
        float first=LIGHT_DISTANCE*a*a,last=LIGHT_DISTANCE*b*b;
        float distance=.5*(first+last);
        float2 densities=ns_cloud_densities(pos+sun*distance,coverage,
            authored,low_active,anvil_active,false,0.0);
        tau+=(densities.x+densities.y)*(last-first);
    }
    return tau;
}
// Sample a curved cirrus sheet on either side of the camera.
float4 ns_high_cirrus(float3 viewdir,float3 sun,out float distance_km) {
    distance_km=0.0;
    bool authored=sky_layer_geometry[0].y>sky_layer_geometry[0].x;
    // Spatial weather may change an enabled band's coverage, never enable
    // an explicitly disabled band or restore zero optical density.
    if(authored && (sky_layer_flow[1].w<.5 || sky_layer_geometry[1].w<=0.0))
        return float4(0.,0.,0.,0.);
    float coverage=authored?sky_layer_geometry[1].z*sky_layer_flow[1].w:sky_cloud.x;
    float optical_density=authored?sky_layer_geometry[1].w:1.0;
    if(sky_flags.w<.5 || (coverage<.001 && sky_spatial_meta.x<.5))return float4(0.,0.,0.,0.);
    float eye_height=clamp(sky_camera_world.y*.001,.001,95.0);
    float layer_height=authored?.5*(sky_layer_geometry[1].x+sky_layer_geometry[1].y):7.6;
    float2 shell=ns_sphere_interval(eye_height,viewdir,layer_height);
    if(shell.x>shell.y)return float4(0.,0.,0.,0.);
    distance_km=eye_height<layer_height?shell.y:shell.x;
    if(distance_km<0.0 || distance_km>=175.0)return float4(0.,0.,0.,0.);
    float2 ground=ns_sphere_interval(eye_height,viewdir,0.0);
    if(ground.x>0.0 && ground.x<distance_km)return float4(0.,0.,0.,0.);
    float4 local=ns_spatial_weather(sky_camera_world.xz*.001+viewdir.xz*distance_km);
    if(sky_spatial_meta.x>.5)coverage=lerp(authored?coverage:sky_spatial_meta.z,local.x,local.w);
    float2 world=sky_camera_world.xz*.001+viewdir.xz*distance_km-
        ns_cloud_displacement(authored?sky_layer_flow[1].xy:float2(1.36,.28));
    float4 front=sky_texture.SampleLevel(sky_sampler,frac(world*.009+float2(.13,.33)),0);
    float3 cell=float3(world.x*.16+world.y*.07,2.6,world.y*.44);
    float wisps=.7*ns_noise3(cell)+.3*ns_noise3(cell*2.1);
    float threshold=lerp(.61,.34,coverage);
    float strands=smoothstep(threshold-.04,threshold+.24,front.r*.56+wisps*.44);
    float convective=lerp(sky_spatial_meta.x>.5?sky_spatial_meta.w:saturate(sky_camera_world.w),local.y,local.w);
    float alpha=smoothstep(0.0,.22,distance_km)*strands*
                smoothstep(0.0,.24,coverage)*clamp(optical_density,0.0,2.0)*.34*(1.0-.65*convective)*
                (1.0-smoothstep(65.0,175.0,distance_km));
    float daylight=saturate(sky_atmo.x);
    float3 color=lerp(float3(.025,.035,.06),float3(.43,.49,.59),daylight);
    float twilight=smoothstep(-.17,.01,sun.y)*(1.0-smoothstep(.01,.28,sun.y));
    color+=float3(.54,.23,.10)*twilight*max(0.0,sky_atmo.z)*
        (.24+.76*pow(saturate(dot(viewdir,sun)),3.0));
    color+=saturate(sky_moon.w)*float3(.20,.28,.43);
    color*=authored?sky_layer_flow[1].z:1.0;
    return float4(color*alpha,alpha);
}

float3 ns_cloud_volume(float3 viewdir,float3 sun,float3 background,float2 pixel,
                       float4 cirrus,float cirrus_distance,out float transmittance) {
    transmittance=1.0-cirrus.a;
    if(sky_flags.w<.5 || (sky_cloud.x<.006 && sky_spatial_meta.x<.5))return background*transmittance+cirrus.rgb;
    float eye_height=clamp(sky_camera_world.y*.001,.001,95.0);
    float3 eye=float3(0.0,eye_height,0.0);
    bool authored=sky_layer_geometry[0].y>sky_layer_geometry[0].x;
    bool low_active=!authored || (sky_layer_flow[0].w>.5 && sky_layer_geometry[0].w>0.0 &&
        (sky_layer_geometry[0].z>0.0 || sky_spatial_meta.x>.5));
    bool anvil_active=(sky_camera_world.w>0.0 || sky_spatial_meta.x>.5) && (!authored ||
        (sky_layer_flow[2].w>.5 && sky_layer_geometry[2].w>0.0 &&
         (sky_layer_geometry[2].z>0.0 || sky_spatial_meta.x>.5)));
    if(!low_active && !anvil_active)return background*transmittance+cirrus.rgb;
    float base_height=authored?sky_layer_geometry[0].x:1.65;
    float top_height=authored?sky_layer_geometry[0].y:4.90;
    if(authored && anvil_active) {
        base_height=low_active?min(base_height,sky_layer_geometry[2].x):sky_layer_geometry[2].x;
        top_height=low_active?max(top_height,sky_layer_geometry[2].y):sky_layer_geometry[2].y;
    }
    float2 outer=ns_sphere_interval(eye_height,viewdir,top_height);
    float2 inner=ns_sphere_interval(eye_height,viewdir,base_height);
    float start=max(0.0,outer.x);
    float end=min(160.0,outer.y);
    // Take the first visible interval of the shell. A camera inside the
    // cloud layer starts integrating at the eye, including above the ground.
    if(inner.y>start) {
        if(inner.x<=start)start=inner.y;
        else end=min(end,inner.x);
    }
    float2 ground=ns_sphere_interval(eye_height,viewdir,0.0);
    if(ground.x>0.0)end=min(end,ground.x);
    if(end<=start)return background*transmittance+cirrus.rgb;
    float3 radiance=float3(0.0,0.0,0.0);
    float throughput=1.0;
    float sun_strength=saturate((sun.y+.09)*3.0)*max(0.0,sky_atmo.z);
    float moon_strength=sky_flags.z>.5?
        .38*max(0.0,sky_atmo.w)*saturate(sky_cloud.w)*
        smoothstep(0.0,.24,sky_moon.y)*(1.0-saturate(sky_atmo.x)):0.0;
    float moon_forward=saturate(.5+.5*dot(viewdir,sky_moon.xyz));
    // Use the dominant directional source for self-shadowing. Moonlit clouds
    // gain interior depth without doubling the secondary light march.
    float3 light_direction=sun_strength>=moon_strength?sun:sky_moon.xyz;
    float light_strength=max(sun_strength,moon_strength);
    float mu=clamp(dot(viewdir,sun),-1.0,1.0);
    float phase_forward=ns_mie_phase(mu,.60);
    float phase_backward=ns_mie_phase(mu,-.23);
    float cloud_phase=min(3.0,phase_forward*.73+phase_backward*.27);
    float3 horizon_light = ns_horizon_color(viewdir, sun);
    float travel=end-start;
    const int CLOUD_STEPS=44;
    float step_target=lerp(.49,.30,saturate(sky_cloud.x));
    int active_steps=int(clamp(ceil(travel/step_target),18.0,float(CLOUD_STEPS)));
    float step_size=travel/float(active_steps);
    // Suppress visible grain at the horizon; only near, well-resolved cloud
    // volumes use a small stable sub-step offset.
    float jitter=.5+(sky_texture.Load(int3(int2(int(pixel.x)&63,int(pixel.y)&63),0)).b-.5)*
        .32*(1.0-smoothstep(7.0,38.0,start));
    float shadow_tau=0.0;
    bool shadow_valid=false;
    bool cirrus_pending=cirrus.a>0.0;
    [loop]for(int i=0;i<CLOUD_STEPS;++i) {
        if(i>=active_steps)break;
        float t=start+(float(i)+jitter)*step_size;
        if(cirrus_pending && cirrus_distance<=t) {
            radiance+=throughput*cirrus.rgb;
            throughput*=1.0-cirrus.a;
            cirrus_pending=false;
        }
        float3 pos=eye+viewdir*t;
        float lod=max(smoothstep(14.0,78.0,t),smoothstep(.32,2.6,step_size));
        float2 densities=ns_cloud_densities(pos,sky_cloud.x,
            authored,low_active,anvil_active,true,lod);
        // Extinction is additive where authored low and anvil bands overlap.
        float density=densities.x+densities.y;
        if(density<.003) {
            shadow_valid=false;
            continue;
        }
        float distance_visibility=1.0-smoothstep(80.0,160.0,t);
        float extinction=density*1.18*distance_visibility;
        float step_trans=exp(-extinction*step_size);
        if(light_strength>.01 && (!shadow_valid || i%3==0)) {
            shadow_tau=ns_light_optical_depth(pos,light_direction,sky_cloud.x,
                authored,low_active,anvil_active);
            shadow_valid=true;
        }
        float light_transmittance=exp(-shadow_tau*1.18);
        float sunlight=sun_strength*light_transmittance;
        float powder=1.0+.28*(1.0-exp(-density*1.8));
        float daylight=saturate(sky_atmo.x);
        float height=ns_altitude(pos);
        float upper=smoothstep(1.65,4.9,height);
        if(authored) {
            float low_upper=smoothstep(sky_layer_geometry[0].x,
                max(sky_layer_geometry[0].y,sky_layer_geometry[0].x+.0001),height);
            float anvil_upper=smoothstep(sky_layer_geometry[2].x,
                max(sky_layer_geometry[2].y,sky_layer_geometry[2].x+.0001),height);
            upper=(densities.x*low_upper+densities.y*anvil_upper)/density;
        }
        // Lower decks remain darker; upper billows receive stronger ambient
        // bounce and a narrow, bounded forward-scattering silver lining.
        float3 ambient=lerp(float3(.025,.038,.063),float3(.28,.36,.46),daylight)*
            (.54+.61*upper);
        float lining=pow(saturate(mu),12.0)*(.15+.20*(1.0-saturate(density)));
        float low_sun=1.0-smoothstep(.015,.32,sun.y);
        float3 solar_color=lerp(float3(.96,.90,.80),float3(1.18,.79,.57),low_sun);
        float3 solar=solar_color*sunlight*
            ((.34+.36*cloud_phase)*powder*(.75+.30*upper)+lining);
        float aerial=1.0-exp(-t*(.010+.026*saturate(sky_atmo.y)));
        float3 lunar=float3(.52,.65,.90)*moon_strength*light_transmittance*(.18+.65*pow(moon_forward,4.0));
        float3 cloud_light=lerp(ambient+solar+lunar,horizon_light,aerial);
        for(int k=0;k<int(sky_spatial_meta.y);++k) {
            float4 source=sky_lightning_sources[k];
            float3 light_pos=source.xyz*.001;
            light_pos.xz-=sky_camera_world.xz*.001;
            float3 delta=pos-light_pos;
            cloud_light+=float3(.64,.79,1.0)*source.w*exp(-dot(delta,delta)*1.8);
        }
        cloud_light+=saturate(sky_moon.w)*float3(.12,.16,.25)*(.45+.55*upper);
        float scattering=authored?
            (densities.x*sky_layer_flow[0].z+densities.y*sky_layer_flow[2].z)/
                (densities.x+densities.y):1.0;
        radiance+=throughput*(1.0-step_trans)*cloud_light*scattering;
        throughput*=step_trans;
        if(throughput<.018)break;
    }
    if(cirrus_pending) {
        radiance+=throughput*cirrus.rgb;
        throughput*=1.0-cirrus.a;
    }
    transmittance=throughput;
    return background*transmittance+radiance;
}
// Phase-correct lunar sphere, not a full disc merely dimmed by phase.
// Sun/moon directions are observer-to-body; near-side surface normal points
// toward the observer. Radius 0.00465 rad is approximately a 0.53 degree disc.
float3 ns_moon_disk(float3 view,float3 sun) {
    if(sky_flags.z<.5 || sky_moon.y<=0.0 || sky_atmo.w<=0.0 ||
       sky_cloud.w<=.0001)return float3(0.,0.,0.);
    float3 moon=normalize(sky_moon.xyz);
    const float radius=.00465;
    if(dot(view,moon)<.999975)return float3(0.,0.,0.);
    float3 reference=abs(moon.y)>.97?float3(0.,0.,1.):float3(0.,1.,0.);
    float3 right=normalize(cross(reference,moon));
    float3 up=normalize(cross(moon,right));
    float2 uv=float2(dot(view,right),dot(view,up))/radius;
    float r2=dot(uv,uv);
    if(r2>=1.04)return float3(0.,0.,0.);
    float3 surface=normalize(right*uv.x+up*uv.y-
                             moon*sqrt(max(0.,1.-r2)));
    float lit=smoothstep(-.045,.075,dot(surface,sun));
    float limb=1.-smoothstep(.87,1.04,r2);
    return float3(.46,.51,.63)*sky_atmo.w*lit*limb;
}
// Stable equatorial star field. Filter the point profile in screen space.
float3 ns_stars(float3 view,float3 sun) {
    float footprint=max(length(ddx(view)),length(ddy(view)));
    if(sky_celestial.w<=0.0 || sun.y>=-.10 || view.y<=.01)return float3(0.,0.,0.);
    float meridian=view.y*sky_celestial.y+view.z*sky_celestial.x;
    float pole=clamp(view.y*sky_celestial.x-view.z*sky_celestial.y,-1.0,1.0);
    float longitude=(abs(view.x)+abs(meridian)>1.e-6?atan2(view.x,meridian):0.0)
        +sky_celestial.z;
    float2 uv=float2(frac(longitude/(2.0*NS_PI)),acos(pole)/NS_PI)*
        float2(512.0,256.0);
    float2 tile=floor(uv);
    float seed=ns_hash3(float3(tile,6.1));
    if(seed>=.12*sky_celestial.w)return float3(0.,0.,0.);
    float2 center=.5+.24*(float2(ns_hash3(float3(tile,17.7)),
        ns_hash3(float3(tile,31.2)))-.5);
    float size=lerp(.065,.20,ns_hash3(float3(tile,2.7)));
    float aa=clamp(footprint*81.5,.025,.17);
    float2 offset=frac(uv)-center;
    float profile=1.0-smoothstep(max(0.0,size-aa),size+aa,length(offset));
    float visibility=(1.0-smoothstep(-.28,-.10,sun.y))*smoothstep(.01,.19,view.y)*
        (1.0-.65*saturate(sky_atmo.y))*(1.0-.65*smoothstep(.14,.70,footprint*81.5));
    float moon_glare=sky_flags.z>.5?
        pow(saturate(dot(view,sky_moon.xyz)),14.0)*sky_cloud.w*
        smoothstep(0.0,.18,sky_moon.y):0.0;
    float3 tint=lerp(float3(1.0,.81,.67),float3(.75,.86,1.0),
        ns_hash3(float3(tile,9.5)));
    return tint*visibility*profile*(.34+.66*size/.20)*(1.0-.72*moon_glare)*.45;
}
float4 sky_pixel_main(SkyPixel input) : SV_Target {
    if(sky_flags.x<.5) {
        float2 uv=float2(frac(input.uv.x),saturate(input.uv.y));
        float3 legacy=sky_texture.Sample(sky_sampler,uv).rgb;
        return float4(saturate(legacy*sky_tint.rgb),1.0);
    }
    const float2 uv=saturate(input.uv);
    // Reconstruct each pixel's world ray from the camera, not from a
    // meshed sky dome or UV coordinates. Exact sky coverage at all pitches.
    float yaw=sky_camera_view.x;
    float pitch=sky_camera_view.y;
    float fov=sky_camera_view.z;
    float aspect=sky_camera_view.w;
    float3 forward=float3(sin(yaw)*cos(pitch),sin(pitch),
                          cos(yaw)*cos(pitch));
    float3 right=float3(cos(yaw),0.,-sin(yaw));
    float3 up=float3(-sin(yaw)*sin(pitch),cos(pitch),
                     -cos(yaw)*sin(pitch));
    float2 ndc=float2(uv.x*2.-1.,1.-uv.y*2.);
    float factor=tan(fov*.5);
    float3 ray=normalize(forward+right*ndc.x*aspect*factor+
                        up*ndc.y*factor);
    float3 sun=normalize(sky_sun.xyz+float3(0.0,.000001,0.0));
    float3 solar_disc;
    float3 sky=ns_atmosphere(ray,sun,solar_disc);
    sky+=ns_stars(ray,sun)+ns_moon_disk(ray,sun);
    float cirrus_distance;
    float4 cirrus=ns_high_cirrus(ray,sun,cirrus_distance);
    float transmittance;
    sky=ns_cloud_volume(ray,sun,sky,input.position.xy,cirrus,cirrus_distance,transmittance);
    // Keep directional sunlight separate from atmospheric and cloud radiance.
    // An optically thick column hides the disc without removing the glow
    // scattered by the lit parts of the cloud.
    sky+=solar_disc*transmittance*smoothstep(.045,.32,transmittance);
    float rain_trans=ns_rain_curtain(ray);
    sky=lerp(float3(.15,.18,.22)*(.13+.87*saturate(sky_atmo.x)),sky,rain_trans);
    return float4(max(sky*sky_tint.rgb,0.0),1.0);
}
)NS_SKY_SHADER";
// atmosphere.glsl SHA-256 d51dbff3c536a53ad964a11e9b2c7943683952adbdd5497c409e365a46e296d8
inline constexpr char sky_atmosphere_glsl[] = R"NS_SKY_SHADER(// NorthStar Engine Sky (Vulkan) вЂ” canonical global physically based
// single-scattering atmosphere + height-bounded, 3D volumetric cloud march.
// Included into NS_GPU_SKY material variant; requires gpu_sky and albedo_sampler.
// Units: kilometres; Earth-like planet with a local ground datum.
const float NS2_PI=3.14159265359;
const float NS2_PLANET_R=6360.0;
const float NS2_ATMOS_TOP=6460.0;
const vec3 NS2_BETA_R=vec3(.005802,.013558,.033100);
const vec3 NS2_BETA_O3=vec3(.000650,.001881,.000085);
float ns2_hash3(vec3 p) {
    p=fract(p*.1031);
    p+=dot(p,p.yzx+33.33);
    return fract((p.x+p.y)*p.z);
}
float ns2_noise3(vec3 p) {
    vec3 i=floor(p),f=fract(p);
    f=f*f*(3.-2.*f);
    float n000=ns2_hash3(i);
    float n100=ns2_hash3(i+vec3(1,0,0));
    float n010=ns2_hash3(i+vec3(0,1,0));
    float n110=ns2_hash3(i+vec3(1,1,0));
    float n001=ns2_hash3(i+vec3(0,0,1));
    float n101=ns2_hash3(i+vec3(1,0,1));
    float n011=ns2_hash3(i+vec3(0,1,1));
    float n111=ns2_hash3(i+vec3(1,1,1));
    return mix(mix(mix(n000,n100,f.x),mix(n010,n110,f.x),f.y),
               mix(mix(n001,n101,f.x),mix(n011,n111,f.x),f.y),f.z);
}
// Distances are in km. eye_height is relative to the local ground datum.
vec2 ns2_sphere_interval(float eye_height,vec3 ray,float layer_height) {
    float b=(NS2_PLANET_R+eye_height)*ray.y;
    float c=(eye_height-layer_height)*(2.0*NS2_PLANET_R+eye_height+layer_height);
    float d=b*b-c;
    if(d<0.0)return vec2(1.0,-1.0);
    float root=sqrt(d);
    // Compute the smaller-magnitude root without subtracting nearly equal values.
    float q=-b-(b>=0.0?root:-root);
    float alternate=abs(q)>1.e-6?c/q:0.0;
    return vec2(min(q,alternate),max(q,alternate));
}
float ns2_altitude(vec3 from_ground) {
    float y=from_ground.y;
    return (2.0*NS2_PLANET_R*y+dot(from_ground,from_ground))/
        (length(from_ground+vec3(0.0,NS2_PLANET_R,0.0))+NS2_PLANET_R);
}
vec3 ns2_horizon_color(vec3 viewdir, vec3 sun) {
    vec3 base_color = mix(vec3(.055,.075,.11), vec3(.23,.315,.395), clamp(gpu_sky.atmo.x,0.0,1.0));
    float twilight = smoothstep(-.18, -.04, sun.y) * (1.0 - smoothstep(.03, .29, sun.y));
    float sunward = smoothstep(-.25, .90, dot(viewdir.xz, sun.xz));
    float near_horizon = 1.0 - smoothstep(.08, .52, abs(viewdir.y));
    return mix(base_color, vec3(.64,.29,.16),
               twilight * sunward * near_horizon * clamp(gpu_sky.atmo.z,0.0,1.0));
}
float ns2_air_mass(float cosine) {
    return 1./max(.055,cosine+.13*exp(-max(cosine,0.)*13.));
}
float ns2_mie_phase(float mu,float g) {
    float gg=g*g;
    return (1.-gg)/(4.*NS2_PI*pow(max(.035,1.+gg-2.*g*mu),1.5));
}
vec3 ns2_atmosphere(vec3 viewdir,vec3 sun,out vec3 solar_disc) {
    solar_disc=vec3(0.);
    float eye_height=clamp(gpu_sky.camera_world.y*.001,.001,95.0);
    vec3 eye=vec3(0.0,eye_height,0.0);
    vec3 horizon_color=ns2_horizon_color(viewdir, sun);
    float above=smoothstep(-.015,.105,viewdir.y);
    float below=1.0-smoothstep(-.38,-.06,viewdir.y);
    vec3 lower=horizon_color*mix(1.0,.56,below);
    if(above<=0.0)return lower;
    vec3 scatter_dir=normalize(vec3(viewdir.x,max(.015,viewdir.y),viewdir.z));
    // Cap the numerical integration length where optical depth is saturated.
    float top=min(480.0,ns2_sphere_interval(eye_height,scatter_dir,
        NS2_ATMOS_TOP-NS2_PLANET_R).y);
    vec3 accumulated=vec3(0.);
    vec3 view_transmittance=vec3(1.);
    float mu=clamp(dot(viewdir,sun),-1.,1.);
    float phase_r=3.*(1.+mu*mu)/(16.*NS2_PI);
    float phase_m=ns2_mie_phase(mu,.76);
    float haze=clamp(gpu_sky.atmo.y,0.,1.);
    float beta_m=.003996*(1.+2.2*haze);
    const int VIEW_STEPS=8;
    for(int i=0;i<VIEW_STEPS;++i) {
        float a=float(i)/float(VIEW_STEPS);
        float b=float(i+1)/float(VIEW_STEPS);
        float t0=top*a*a;
        float t1=top*b*b;
        float ds=t1-t0;
        vec3 pos=eye+scatter_dir*(.5*(t0+t1));
        float h=max(0.,ns2_altitude(pos));
        float rho_r=exp(-h/8.);
        float rho_m=exp(-h/1.2);
        float rho_o=exp(-max(0.,h-23.)*.07)*
                    smoothstep(8.,20.,h)*(1.-smoothstep(40.,65.,h));
        vec3 extinction=NS2_BETA_R*rho_r+
                        vec3(beta_m*rho_m)+NS2_BETA_O3*rho_o;
        float sun_mu=dot(normalize(pos+vec3(0.0,NS2_PLANET_R,0.0)),sun);
        float visibility=smoothstep(-.085,.015,sun_mu);
        float air_mass=ns2_air_mass(sun_mu);
        vec3 trans_sun=exp(-(NS2_BETA_R*(8.*rho_r)+
            vec3(beta_m*(1.2*rho_m))+NS2_BETA_O3*(13.*rho_o))*air_mass);
        vec3 scatter=NS2_BETA_R*(rho_r*phase_r)+
                     vec3(beta_m*rho_m*phase_m);
        vec3 interval=exp(-extinction*ds);
        vec3 source=scatter*trans_sun*visibility*
                    max(0.,gpu_sky.atmo.z)*14.;
        accumulated+=view_transmittance*source*
                     (vec3(1.)-interval)/max(extinction,vec3(.00001));
        view_transmittance*=interval;
    }
    vec3 night=vec3(.0022,.0030,.0080)*
        (1.+2.*pow(1.-abs(viewdir.y),4.));
    vec3 color=accumulated+view_transmittance*night*
               (1.-clamp(gpu_sky.atmo.x,0.,1.));
    if(gpu_sky.flags.y>.5 && gpu_sky.sun_dir.y>-.06) {
        float disc=smoothstep(.999985,.999990,mu);
        vec3 radiance=vec3(18.,16.4,13.5)*max(0.,gpu_sky.atmo.z);
        vec3 eye_trans=exp(-(NS2_BETA_R*8.+
            vec3(beta_m*1.2)+NS2_BETA_O3*13.)*ns2_air_mass(sun.y));
        solar_disc=radiance*disc*eye_trans*smoothstep(0.0,.02,viewdir.y)*smoothstep(-.06,.02,sun.y);
    }
    float horizon=1.0-smoothstep(.04,.36,viewdir.y);
    float horizon_blend=(.12+.32*haze)*horizon;
    color=mix(color,horizon_color,horizon_blend);
    solar_disc*=above*(1.0-horizon_blend);
    return mix(lower,max(color,vec3(0.0,0.0,0.0)),above);
}
// Canonical Vulkan parity with HLSL: 3D Worley/Perlin shapes, fine erosion,
// 2D weather coverage and stable screen-space raymarch jitter.
float ns2_worley3(vec3 p) {
    vec3 base=floor(p),local=fract(p);
    float nearest=10.;
    for(int z=-1;z<=1;++z)
    for(int y=-1;y<=1;++y)
    for(int x=-1;x<=1;++x) {
        vec3 offset=vec3(x,y,z);
        float id=ns2_hash3(base+offset);
        vec3 feature=fract(vec3(id,id*1.6180339,id*2.41421356)*
                            vec3(1.,1.3,1.7));
        vec3 d=offset+feature-local;
        nearest=min(nearest,dot(d,d));
    }
    return sqrt(nearest);
}
// Band wind is expressed in the frame of the prevailing wind: downstream, right.
vec2 ns2_cloud_displacement(vec2 coefficients) {
    vec2 prevailing=gpu_sky.wind_world.xy;
    return prevailing*coefficients.x+
        vec2(prevailing.y,-prevailing.x)*coefficients.y;
}

// Shared analytic field: evaluate the same smooth elliptic cells and
// moving fronts as SkyAtmosphereFrame::at, in absolute world XZ kilometres.
vec4 ns2_spatial_weather(vec2 world) {
    vec3 total=vec3(0.,0.,0.);
    float weight=0.,remaining=1.;
    for(int k=0;k<int(gpu_sky.spatial_meta.x);++k) {
        vec4 g=gpu_sky.spatial_geometry[k],w=gpu_sky.spatial_weather[k];
        vec2 d=(world-g.xy)*g.zw;
        float q=w.w<0.?(.5-.5*(d.x+d.y)):(1.-length(d));
        q=clamp(q,0.0,1.0);q=q*q*(3.-2.*q);
        float a=q*abs(w.w);
        total+=a*w.xyz;weight+=a;remaining*=1.-a;
    }
    return vec4(total/max(weight,1.e-6),1.-remaining);
}
// Integrate a distant precipitation curtain below the default cloud layer.
// Exact horizontal ellipse entry/exit prevents small cells vanishing between
// sparse ray steps. This is sky extinction, not foreground particle rain.
float ns2_rain_curtain(vec3 ray) {
    if(gpu_sky.spatial_meta.x<.5 || gpu_sky.flags.w<.5)return 1.;
    float eye=clamp(gpu_sky.camera_world.y*.001/95.,0.0,1.0)*95.;
    float lo=0.,hi=100.;
    if(abs(ray.y)<1.e-5) {
        if(eye>1.65)return 1.;
    }else {
        float a=-eye/ray.y,b=(1.65-eye)/ray.y;
        lo=max(lo,min(a,b));hi=min(hi,max(a,b));
    }
    if(hi<=lo)return 1.;
    vec2 world=gpu_sky.camera_world.xz*.001;
    float tau=0.;
    for(int k=0;k<int(gpu_sky.spatial_meta.x);++k) {
        vec4 g=gpu_sky.spatial_geometry[k],w=gpu_sky.spatial_weather[k];
        if(w.z<=.001)continue;
        vec2 o=(world-g.xy)*g.zw,d=ray.xz*g.zw;
        float first=lo,last=hi;
        if(w.w>=0.) {
            float aa=dot(d,d),bb=dot(o,d),cc=dot(o,o)-1.;
            if(aa<1.e-10){if(cc>=0.)continue;}
            else {
                float discr=bb*bb-aa*cc;
                if(discr<=0.)continue;
                float root=sqrt(discr);
                first=max(first,(-bb-root)/aa);last=min(last,(-bb+root)/aa);
            }
        }
        if(last<=first)continue;
        float integral=0.;
        for(int j=0;j<4;++j) {
            float t=first+(last-first)*(float(j)+.5)*.25;
            vec2 d0=o+d*t;
            float q=w.w<0.?(.5-.5*(d0.x+d0.y)):(1.-length(d0));
            q=clamp(q,0.0,1.0);integral+=q*q*(3.-2.*q);
        }
        tau+=.80*w.z*abs(w.w)*integral*(last-first)*.25;
    }
    return exp(-min(tau,16.));
}
float ns2_low_cloud_density(vec2 world,float height,float coverage,
                           bool authored,bool detailed,float lod,vec4 local) {
    if(authored && (height<=gpu_sky.layer_geometry[0].x || height>=gpu_sky.layer_geometry[0].y))
        return 0.0;
    coverage=mix(authored?gpu_sky.layer_geometry[0].z:coverage,local.x,local.w);
    float convection=mix(gpu_sky.spatial_meta.x>.5?gpu_sky.spatial_meta.w:clamp(gpu_sky.camera_world.w,0.0,1.0),local.y,local.w);
    // High coverage in stable air builds a sheet. Strong convection retains
    // taller, separate cells under the same large-scale weather field.
    float deck=smoothstep(.56,.90,coverage)*(1.0-.84*convection);
    vec2 displacement=ns2_cloud_displacement(authored?gpu_sky.layer_flow[0].xy:vec2(1.0,0.0));
    world-=displacement;
    vec4 weather=textureLod(albedo_sampler,fract(world*.0105),0.0);
    float local_coverage=clamp(coverage*mix(.55+.80*weather.r,.88+.26*weather.r,deck),0.0,1.0);
    if(local_coverage<.004)return 0.0;
    float morphology=mix(smoothstep(.16,.84,weather.g),1.0,convection*.72);
    float cloud_base=authored?gpu_sky.layer_geometry[0].x:mix(1.80,1.67,morphology);
    float billow_top=mix(3.30,4.90,max(weather.g,convection*.86));
    float cloud_top=authored?gpu_sky.layer_geometry[0].y:mix(billow_top,2.88,deck);
    float thickness=cloud_top-cloud_base;
    float vertical=smoothstep(cloud_base,cloud_base+min(.26,thickness*.4),height)*
        (1.0-smoothstep(cloud_top-min(.68,thickness*.4),cloud_top,height));
    if(vertical<.001)return 0.0;
    float height_fraction=clamp((height-cloud_base)/thickness,0.0,1.0);
    // The upper mass moves faster in the prevailing wind frame. Integrated
    // displacement keeps deformation continuous when wind speed changes and
    // freezes every scale together when the simulation clock is paused.
    float shear=height_fraction*(.10+.14*convection);
    vec2 advected=world-displacement*shear;
    vec3 cell=vec3(advected.x*.36,height*.68,advected.y*.36);
    float broad=ns2_noise3(cell*.49);
    float billow=mix(ns2_noise3(cell),broad,lod*.8);
    float shape=mix(.77*billow+.23*broad,.54*billow+.46*broad,morphology);
    shape=mix(shape,.36*billow+.64*broad,deck);
    float threshold=mix(.78,mix(.29,.36,deck),local_coverage);
    // Cumulus columns narrow towards their tops; stable overcast keeps its
    // broad sheet. This changes the silhouette, not just the layer opacity.
    threshold+=.11*smoothstep(.55,1.0,height_fraction)*(1.0-.75*deck)*(1.0-.40*convection);
    float storm_core=smoothstep(.06,.68,local.w)*smoothstep(.55,.96,local.x)*
        smoothstep(.30,.85,local.y);
    // The spatial moisture/convection field sets the large-scale mass.
    // Noise still sculpts the billows and their boundaries.
    if(storm_core>.001)shape=max(shape,threshold-.075+storm_core*(.25+.11*billow));
    if(shape<threshold-.16)return 0.0;
    if(detailed && lod<.82) {
        float cellular=1.0-clamp(ns2_worley3(cell*.91)*.87,0.0,1.0);
        float weight=mix(.33,.19,deck)*(1.0-smoothstep(.28,.82,lod));
        shape=mix(shape,cellular,weight);
    }
    float body=max(smoothstep(threshold-.075,threshold+.15,shape),
                   storm_core*(.76+.24*billow));
    if(detailed && lod<.72 && body>.005) {
        // Small eddies drift separately from the broad mass without another
        // noise octave or a wall-clock phase that would move a paused sky.
        vec3 detail=cell*3.2+vec3(8.3,3.7,5.2)-
            vec3(displacement.x,0.0,displacement.y)*.11;
        float erosion=.68*ns2_noise3(detail)+.32*ns2_noise3(detail*2.57);
        float edge=smoothstep(0.0,.18,body)*(1.0-body);
        body=clamp(body-(1.0-erosion)*mix(.36,.19,deck)*edge*(.65+.70*height_fraction)*
            (1.0-smoothstep(.18,.72,lod)),0.0,1.0);
    }
    float optical_density=authored?gpu_sky.layer_geometry[0].w:1.0;
    return body*vertical*optical_density*smoothstep(0.0,.15,coverage)*
        mix(1.0,.66+.34*billow,deck)*(1.+1.45*storm_core);
}

float ns2_anvil_cloud_density(vec2 world,float height,float coverage,bool authored,vec4 local) {
    float base=authored?gpu_sky.layer_geometry[2].x:3.45;
    float top=authored?gpu_sky.layer_geometry[2].y:4.90;
    if(height<=base || height>=top)return 0.0;
    coverage=mix(authored?gpu_sky.layer_geometry[2].z:coverage,local.x,local.w);
    float thickness=top-base;
    float shelf=smoothstep(base,base+min(.60,thickness*.45),height)*
        (1.0-smoothstep(top-min(.40,thickness*.45),top,height));
    vec2 displacement=ns2_cloud_displacement(authored?gpu_sky.layer_flow[2].xy:vec2(.85,-.18));
    world-=displacement;
    float front=textureLod(albedo_sampler,fract(world*.0105),0.0).r;
    float local_coverage=clamp(coverage*(.55+.80*front),0.0,1.0);
    float height_fraction=clamp((height-base)/thickness,0.0,1.0);
    vec2 shelf_world=world-displacement*(.12*height_fraction);
    // The shelf has vertical structure and wind shear instead of extruding
    // one two-dimensional pattern through its entire thickness.
    float shelf_noise=ns2_noise3(vec3(shelf_world.x*.22,4.1+height_fraction*.8,shelf_world.y*.22));
    float threshold=mix(.67,.35,local_coverage);
    float strength=authored?gpu_sky.layer_geometry[2].w:1.0;
    return mix(gpu_sky.spatial_meta.x>.5?gpu_sky.spatial_meta.w:clamp(gpu_sky.camera_world.w,0.0,1.0),local.y,local.w)*strength*shelf*.85*
        smoothstep(threshold,threshold+.23,shelf_noise+.12*front)*
        smoothstep(0.0,.18,coverage);
}

vec2 ns2_cloud_densities(vec3 pos,float coverage,bool authored,bool low_active,
                          bool anvil_active,bool detailed,float lod) {
    float height=ns2_altitude(pos);
    vec2 world=pos.xz+gpu_sky.camera_world.xz*.001;
    vec4 local=ns2_spatial_weather(world);
    if(gpu_sky.spatial_meta.x>.5)coverage=gpu_sky.spatial_meta.z;
    // Sample the field upstream of the current point so the pattern follows
    // the integrated world displacement. Each band has its own weather front.
    vec2 densities=vec2(0.0,0.0);
    if(low_active)
        densities.x=ns2_low_cloud_density(world,height,coverage,authored,detailed,lod,local);
    if(anvil_active)
        densities.y=ns2_anvil_cloud_density(world,height,coverage,authored,local);
    return densities;
}

float ns2_light_optical_depth(vec3 pos,vec3 sun,float coverage,bool authored,
                              bool low_active,bool anvil_active) {
    const int LIGHT_STEPS=6;
    const float LIGHT_DISTANCE=4.2;
    float tau=0.0;
    for(int j=0;j<LIGHT_STEPS;++j) {
        // Concentrate the same six probes near the sample. Uniform probes
        // started 350 m away and missed self-shadowing in thin cloud bands.
        float a=float(j)/float(LIGHT_STEPS),b=float(j+1)/float(LIGHT_STEPS);
        float first=LIGHT_DISTANCE*a*a,last=LIGHT_DISTANCE*b*b;
        float distance=.5*(first+last);
        vec2 densities=ns2_cloud_densities(pos+sun*distance,coverage,
            authored,low_active,anvil_active,false,0.0);
        tau+=(densities.x+densities.y)*(last-first);
    }
    return tau;
}
// Sample a curved cirrus sheet on either side of the camera.
vec4 ns2_high_cirrus(vec3 viewdir,vec3 sun,out float distance_km) {
    distance_km=0.0;
    bool authored=gpu_sky.layer_geometry[0].y>gpu_sky.layer_geometry[0].x;
    // Spatial weather may change an enabled band's coverage, never enable
    // an explicitly disabled band or restore zero optical density.
    if(authored && (gpu_sky.layer_flow[1].w<.5 || gpu_sky.layer_geometry[1].w<=0.0))
        return vec4(0.,0.,0.,0.);
    float coverage=authored?gpu_sky.layer_geometry[1].z*gpu_sky.layer_flow[1].w:gpu_sky.clouds.x;
    float optical_density=authored?gpu_sky.layer_geometry[1].w:1.0;
    if(gpu_sky.flags.w<.5 || (coverage<.001 && gpu_sky.spatial_meta.x<.5))return vec4(0.,0.,0.,0.);
    float eye_height=clamp(gpu_sky.camera_world.y*.001,.001,95.0);
    float layer_height=authored?.5*(gpu_sky.layer_geometry[1].x+gpu_sky.layer_geometry[1].y):7.6;
    vec2 shell=ns2_sphere_interval(eye_height,viewdir,layer_height);
    if(shell.x>shell.y)return vec4(0.,0.,0.,0.);
    distance_km=eye_height<layer_height?shell.y:shell.x;
    if(distance_km<0.0 || distance_km>=175.0)return vec4(0.,0.,0.,0.);
    vec2 ground=ns2_sphere_interval(eye_height,viewdir,0.0);
    if(ground.x>0.0 && ground.x<distance_km)return vec4(0.,0.,0.,0.);
    vec4 local=ns2_spatial_weather(gpu_sky.camera_world.xz*.001+viewdir.xz*distance_km);
    if(gpu_sky.spatial_meta.x>.5)coverage=mix(authored?coverage:gpu_sky.spatial_meta.z,local.x,local.w);
    vec2 world=gpu_sky.camera_world.xz*.001+viewdir.xz*distance_km-
        ns2_cloud_displacement(authored?gpu_sky.layer_flow[1].xy:vec2(1.36,.28));
    vec4 front=textureLod(albedo_sampler,fract(world*.009+vec2(.13,.33)),0.0);
    vec3 cell=vec3(world.x*.16+world.y*.07,2.6,world.y*.44);
    float wisps=.7*ns2_noise3(cell)+.3*ns2_noise3(cell*2.1);
    float threshold=mix(.61,.34,coverage);
    float strands=smoothstep(threshold-.04,threshold+.24,front.r*.56+wisps*.44);
    float convective=mix(gpu_sky.spatial_meta.x>.5?gpu_sky.spatial_meta.w:clamp(gpu_sky.camera_world.w,0.0,1.0),local.y,local.w);
    float alpha=smoothstep(0.0,.22,distance_km)*strands*
                smoothstep(0.0,.24,coverage)*clamp(optical_density,0.0,2.0)*.34*(1.0-.65*convective)*
                (1.0-smoothstep(65.0,175.0,distance_km));
    float daylight=clamp(gpu_sky.atmo.x,0.0,1.0);
    vec3 color=mix(vec3(.025,.035,.06),vec3(.43,.49,.59),daylight);
    float twilight=smoothstep(-.17,.01,sun.y)*(1.0-smoothstep(.01,.28,sun.y));
    color+=vec3(.54,.23,.10)*twilight*max(0.0,gpu_sky.atmo.z)*
        (.24+.76*pow(clamp(dot(viewdir,sun),0.0,1.0),3.0));
    color+=clamp(gpu_sky.moon_dir.w,0.0,1.0)*vec3(.20,.28,.43);
    color*=authored?gpu_sky.layer_flow[1].z:1.0;
    return vec4(color*alpha,alpha);
}

vec3 ns2_cloud_volume(vec3 viewdir,vec3 sun,vec3 background,
                       vec4 cirrus,float cirrus_distance,out float transmittance) {
    transmittance=1.0-cirrus.a;
    if(gpu_sky.flags.w<.5 || (gpu_sky.clouds.x<.006 && gpu_sky.spatial_meta.x<.5))return background*transmittance+cirrus.rgb;
    float eye_height=clamp(gpu_sky.camera_world.y*.001,.001,95.0);
    vec3 eye=vec3(0.0,eye_height,0.0);
    bool authored=gpu_sky.layer_geometry[0].y>gpu_sky.layer_geometry[0].x;
    bool low_active=!authored || (gpu_sky.layer_flow[0].w>.5 && gpu_sky.layer_geometry[0].w>0.0 &&
        (gpu_sky.layer_geometry[0].z>0.0 || gpu_sky.spatial_meta.x>.5));
    bool anvil_active=(gpu_sky.camera_world.w>0.0 || gpu_sky.spatial_meta.x>.5) && (!authored ||
        (gpu_sky.layer_flow[2].w>.5 && gpu_sky.layer_geometry[2].w>0.0 &&
         (gpu_sky.layer_geometry[2].z>0.0 || gpu_sky.spatial_meta.x>.5)));
    if(!low_active && !anvil_active)return background*transmittance+cirrus.rgb;
    float base_height=authored?gpu_sky.layer_geometry[0].x:1.65;
    float top_height=authored?gpu_sky.layer_geometry[0].y:4.90;
    if(authored && anvil_active) {
        base_height=low_active?min(base_height,gpu_sky.layer_geometry[2].x):gpu_sky.layer_geometry[2].x;
        top_height=low_active?max(top_height,gpu_sky.layer_geometry[2].y):gpu_sky.layer_geometry[2].y;
    }
    vec2 outer=ns2_sphere_interval(eye_height,viewdir,top_height);
    vec2 inner=ns2_sphere_interval(eye_height,viewdir,base_height);
    float start=max(0.0,outer.x);
    float end=min(160.0,outer.y);
    // Take the first visible interval of the shell. A camera inside the
    // cloud layer starts integrating at the eye, including above the ground.
    if(inner.y>start) {
        if(inner.x<=start)start=inner.y;
        else end=min(end,inner.x);
    }
    vec2 ground=ns2_sphere_interval(eye_height,viewdir,0.0);
    if(ground.x>0.0)end=min(end,ground.x);
    if(end<=start)return background*transmittance+cirrus.rgb;
    vec3 radiance=vec3(0.0,0.0,0.0);
    float throughput=1.0;
    float sun_strength=clamp((sun.y+.09)*3.,0.,1.)*
                       max(0.,gpu_sky.atmo.z);
    float moon_strength=gpu_sky.flags.z>.5?
        .38*max(0.0,gpu_sky.atmo.w)*clamp(gpu_sky.clouds.w,0.0,1.0)*
        smoothstep(0.0,.24,gpu_sky.moon_dir.y)*(1.0-clamp(gpu_sky.atmo.x,0.0,1.0)):0.0;
    float moon_forward=clamp(.5+.5*dot(viewdir,gpu_sky.moon_dir.xyz),0.0,1.0);
    // Use the dominant directional source for self-shadowing. Moonlit clouds
    // gain interior depth without doubling the secondary light march.
    vec3 light_direction=sun_strength>=moon_strength?sun:gpu_sky.moon_dir.xyz;
    float light_strength=max(sun_strength,moon_strength);
    float mu=clamp(dot(viewdir,sun),-1.0,1.0);
    float phase_forward=ns2_mie_phase(mu,.60);
    float phase_backward=ns2_mie_phase(mu,-.23);
    float cloud_phase=min(3.,phase_forward*.73+phase_backward*.27);
    vec3 horizon_light = ns2_horizon_color(viewdir, sun);
    float travel=end-start;
    const int CLOUD_STEPS=44;
    float step_target=mix(.49,.30,clamp(gpu_sky.clouds.x,0.0,1.0));
    int active_steps=int(clamp(ceil(travel/step_target),18.0,float(CLOUD_STEPS)));
    float step_size=travel/float(active_steps);
    // Suppress visible grain at the horizon; only near, well-resolved cloud
    // volumes use a small stable sub-step offset.
    float jitter=.5+(texelFetch(albedo_sampler,ivec2(gl_FragCoord.xy)&ivec2(63),0).b-.5)*
        .32*(1.0-smoothstep(7.0,38.0,start));
    float shadow_tau=0.;
    bool shadow_valid=false;
    bool cirrus_pending=cirrus.a>0.0;
    for(int i=0;i<CLOUD_STEPS;++i) {
        if(i>=active_steps)break;
        float t=start+(float(i)+jitter)*step_size;
        if(cirrus_pending && cirrus_distance<=t) {
            radiance+=throughput*cirrus.rgb;
            throughput*=1.0-cirrus.a;
            cirrus_pending=false;
        }
        vec3 p=eye+viewdir*t;
        float lod=max(smoothstep(14.0,78.0,t),smoothstep(.32,2.6,step_size));
        vec2 densities=ns2_cloud_densities(p,gpu_sky.clouds.x,
            authored,low_active,anvil_active,true,lod);
        // Extinction is additive where authored low and anvil bands overlap.
        float density=densities.x+densities.y;
        if(density<.003) {
            shadow_valid=false;
            continue;
        }
        float distance_visibility=1.0-smoothstep(80.0,160.0,t);
        float extinction=density*1.18*distance_visibility;
        float step_trans=exp(-extinction*step_size);
        if(light_strength>.01 && (!shadow_valid || i%3==0)) {
            shadow_tau=ns2_light_optical_depth(p,light_direction,gpu_sky.clouds.x,
                authored,low_active,anvil_active);
            shadow_valid=true;
        }
        float light_transmittance=exp(-shadow_tau*1.18);
        float sunlight=sun_strength*light_transmittance;
        float powder=1.0+.28*(1.0-exp(-density*1.8));
        float daylight=clamp(gpu_sky.atmo.x,0.0,1.0);
        float height=ns2_altitude(p);
        float upper=smoothstep(1.65,4.9,height);
        if(authored) {
            float low_upper=smoothstep(gpu_sky.layer_geometry[0].x,
                max(gpu_sky.layer_geometry[0].y,gpu_sky.layer_geometry[0].x+.0001),height);
            float anvil_upper=smoothstep(gpu_sky.layer_geometry[2].x,
                max(gpu_sky.layer_geometry[2].y,gpu_sky.layer_geometry[2].x+.0001),height);
            upper=(densities.x*low_upper+densities.y*anvil_upper)/density;
        }
        vec3 ambient=mix(vec3(.025,.038,.063),vec3(.28,.36,.46),daylight)*
            (.54+.61*upper);
        float lining=pow(clamp(mu,0.0,1.0),12.0)*(.15+.20*(1.0-clamp(density,0.0,1.0)));
        float low_sun=1.0-smoothstep(.015,.32,sun.y);
        vec3 solar_color=mix(vec3(.96,.90,.80),vec3(1.18,.79,.57),low_sun);
        vec3 solar=solar_color*sunlight*
            ((.34+.36*cloud_phase)*powder*(.75+.30*upper)+lining);
        float aerial=1.0-exp(-t*(.010+.026*clamp(gpu_sky.atmo.y,0.0,1.0)));
        vec3 lunar=vec3(.52,.65,.90)*moon_strength*light_transmittance*(.18+.65*pow(moon_forward,4.0));
        vec3 cloud_light=mix(ambient+solar+lunar,horizon_light,aerial);
        for(int k=0;k<int(gpu_sky.spatial_meta.y);++k) {
            vec4 source=gpu_sky.lightning_sources[k];
            vec3 light_pos=source.xyz*.001;
            light_pos.xz-=gpu_sky.camera_world.xz*.001;
            vec3 delta=p-light_pos;
            cloud_light+=vec3(.64,.79,1.0)*source.w*exp(-dot(delta,delta)*1.8);
        }
        cloud_light+=clamp(gpu_sky.moon_dir.w,0.0,1.0)*vec3(.12,.16,.25)*(.45+.55*upper);
        float scattering=authored?
            (densities.x*gpu_sky.layer_flow[0].z+densities.y*gpu_sky.layer_flow[2].z)/
                (densities.x+densities.y):1.0;
        radiance+=throughput*(1.0-step_trans)*cloud_light*scattering;
        throughput*=step_trans;
        if(throughput<.018)break;
    }
    if(cirrus_pending) {
        radiance+=throughput*cirrus.rgb;
        throughput*=1.0-cirrus.a;
    }
    transmittance=throughput;
    return background*transmittance+radiance;
}
// Physically oriented illuminated hemisphere. The lunar phase changes
// the visible shape rather than just scaling a permanently full disc.
vec3 ns2_moon_disk(vec3 view,vec3 sun) {
    if(gpu_sky.flags.z<.5 || gpu_sky.moon_dir.y<=0. ||
       gpu_sky.atmo.w<=0. || gpu_sky.clouds.w<=.0001)return vec3(0.);
    vec3 moon=normalize(gpu_sky.moon_dir.xyz);
    const float radius=.00465;
    if(dot(view,moon)<.999975)return vec3(0.);
    vec3 reference=abs(moon.y)>.97?vec3(0.,0.,1.):vec3(0.,1.,0.);
    vec3 right=normalize(cross(reference,moon));
    vec3 up=normalize(cross(moon,right));
    vec2 uv=vec2(dot(view,right),dot(view,up))/radius;
    float r2=dot(uv,uv);
    if(r2>=1.04)return vec3(0.);
    vec3 surface=normalize(right*uv.x+up*uv.y-
                           moon*sqrt(max(0.,1.-r2)));
    float lit=smoothstep(-.045,.075,dot(surface,sun));
    float limb=1.-smoothstep(.87,1.04,r2);
    return vec3(.46,.51,.63)*gpu_sky.atmo.w*lit*limb;
}
// Stable equatorial star field. Filter the point profile in screen space.
vec3 ns2_stars(vec3 view,vec3 sun) {
    float footprint=max(length(dFdx(view)),length(dFdy(view)));
    if(gpu_sky.celestial.w<=0.0 || sun.y>=-.10 || view.y<=.01)return vec3(0.,0.,0.);
    float meridian=view.y*gpu_sky.celestial.y+view.z*gpu_sky.celestial.x;
    float pole=clamp(view.y*gpu_sky.celestial.x-view.z*gpu_sky.celestial.y,-1.0,1.0);
    float longitude=(abs(view.x)+abs(meridian)>1.e-6?atan(view.x,meridian):0.0)
        +gpu_sky.celestial.z;
    vec2 uv=vec2(fract(longitude/(2.0*NS2_PI)),acos(pole)/NS2_PI)*
        vec2(512.0,256.0);
    vec2 tile=floor(uv);
    float seed=ns2_hash3(vec3(tile,6.1));
    if(seed>=.12*gpu_sky.celestial.w)return vec3(0.,0.,0.);
    vec2 center=.5+.24*(vec2(ns2_hash3(vec3(tile,17.7)),
        ns2_hash3(vec3(tile,31.2)))-.5);
    float size=mix(.065,.20,ns2_hash3(vec3(tile,2.7)));
    float aa=clamp(footprint*81.5,.025,.17);
    vec2 offset=fract(uv)-center;
    float profile=1.0-smoothstep(max(0.0,size-aa),size+aa,length(offset));
    float visibility=(1.0-smoothstep(-.28,-.10,sun.y))*smoothstep(.01,.19,view.y)*
        (1.0-.65*clamp(gpu_sky.atmo.y,0.0,1.0))*(1.0-.65*smoothstep(.14,.70,footprint*81.5));
    float moon_glare=gpu_sky.flags.z>.5?
        pow(clamp(dot(view,gpu_sky.moon_dir.xyz),0.0,1.0),14.0)*gpu_sky.clouds.w*
        smoothstep(0.0,.18,gpu_sky.moon_dir.y):0.0;
    vec3 tint=mix(vec3(1.0,.81,.67),vec3(.75,.86,1.0),
        ns2_hash3(vec3(tile,9.5)));
    return tint*visibility*profile*(.34+.66*size/.20)*(1.0-.72*moon_glare)*.45;
}
vec4 ns_render_gpu_sky(vec3 viewdir,vec4 tint) {
    vec3 sun=normalize(gpu_sky.sun_dir.xyz+vec3(0.,.000001,0.));
    vec3 solar_disc;
    vec3 sky=ns2_atmosphere(viewdir,sun,solar_disc);
    sky+=ns2_stars(viewdir,sun)+ns2_moon_disk(viewdir,sun);
    float cirrus_distance;
    vec4 cirrus=ns2_high_cirrus(viewdir,sun,cirrus_distance);
    float transmittance;
    sky=ns2_cloud_volume(viewdir,sun,sky,cirrus,cirrus_distance,transmittance);
    // Keep directional sunlight separate from atmospheric and cloud radiance.
    // An optically thick column hides the disc without removing the glow
    // scattered by the lit parts of the cloud.
    sky+=solar_disc*transmittance*smoothstep(.045,.32,transmittance);
    float rain_trans=ns2_rain_curtain(viewdir);
    sky=mix(vec3(.15,.18,.22)*(.13+.87*clamp(gpu_sky.atmo.x,0.0,1.0)),sky,rain_trans);
    return vec4(max(sky*tint.rgb,vec3(0.)),1.);
}
)NS_SKY_SHADER";
// sun_optics.hlsl SHA-256 12a9eaeb91b0a1a859eea2670f4d72f973dc722d47eeea62b3dc597ca1127ab4
inline constexpr char sky_sun_optics_hlsl[] = R"NS_SKY_SHADER(// Root Engine Sky sensor optics. Added to HDR *after* opaque geometry, so
// the sun and its bloom are occluded by the real scene before flare appears.
// Requires hdr_scene, scene_sampler, sun_screen, sun_optics in the including PS.
float ns_optics_brightness(float2 uv) {
    float3 light=max(hdr_scene.SampleLevel(scene_sampler,saturate(uv),0).rgb,0.);
    return saturate((dot(light,float3(.2126,.7152,.0722))-1.12)*.65);
}
float3 ns_sun_optics(float2 uv) {
    if(sun_optics.x<=0.001 || sun_screen.z<=0.5)
        return float3(0.,0.,0.);
    float2 center=sun_screen.xy;
    float2 pixel=float2(1.0/max(viewport_size.x,1.),1.0/max(viewport_size.y,1.));
    float visibility=0.;
    [unroll]for(int y=-2;y<=2;++y)
        [unroll]for(int x=-2;x<=2;++x)
            visibility=max(visibility,ns_optics_brightness(center+float2(x,y)*pixel*2.));
    if(visibility<.005)return float3(0.,0.,0.);
    float2 axis=(center-float2(.5,.5));
    float2 dp=uv-center;
    // Backlit radial shafts: sample the rendered HDR scene, not the sky
    // uniform alone. World geometry can therefore block the source.
    float shafts=0.;
    [unroll]for(int i=0;i<10;++i) {
        float t=(float(i)+.7)/10.;
        float2 probe=uv-dp*t*.92;
        float nearSun=saturate(1.-length(probe-center)*4.);
        shafts+=ns_optics_brightness(probe)*nearSun*(1.-t*.43);
    }
    shafts*=.10*visibility;
    float3 rays=shafts*float3(.91,.70,.45)*max(0.,sun_optics.y);
    // Optical ghosts lie on the line through the optical axis.
    float2 ghosts[4]={
        center-axis*.72,center-axis*1.53,
        center-axis*2.17,center-axis*2.7
    };
    float radii[4]={.038,.063,.023,.044};
    float strengths[4]={.17,.065,.14,.07};
    float3 colors[4]={
        float3(.25,.52,.82),float3(.90,.32,.15),
        float3(.38,.82,.59),float3(.60,.36,.88)
    };
    float3 flare=0.;
    [unroll]for(int j=0;j<4;++j) {
        float2 ellipse=(uv-ghosts[j])*float2(viewport_size.x/max(viewport_size.y,1.),1.);
        float d=length(ellipse)/radii[j];
        float ghost=exp(-d*d*2.8);
        flare+=colors[j]*ghost*strengths[j];
    }
    float2 streak=(uv-center)*float2(1.,7.);
    float anamorphic=exp(-dot(streak,streak)*13.)*.11;
    flare+=float3(.46,.60,.88)*anamorphic;
    return rays+flare*visibility*max(0.,sun_optics.z);
}
)NS_SKY_SHADER";
// sun_optics.glsl SHA-256 e5998d04d1bf1fa6ef07071a8184ea498469174ab5ab977790ba629592735dd1
inline constexpr char sky_sun_optics_glsl[] = R"NS_SKY_SHADER(// Root Engine Sky sensor optics for Vulkan HDR compositor.
// GLSL caller declares scene_color sampler2D, params.viewport, solar screen UV.
float ns_optics_brightness(vec2 uv) {
    vec3 value=max(texture(scene_color,clamp(uv,vec2(0.),vec2(1.))).rgb,vec3(0.));
    return clamp((dot(value,vec3(.2126,.7152,.0722))-1.12)*.65,0.,1.);
}
vec3 ns_sun_optics(vec2 uv, vec4 sun_screen, vec4 sun_optics, vec4 viewport) {
    if(sun_optics.x<=.001 || sun_screen.z<=.5) return vec3(0.);
    vec2 center=sun_screen.xy;
    vec2 pixel=viewport.zw;
    float visibility=0.;
    for(int y=-2;y<=2;++y)
      for(int x=-2;x<=2;++x)
        visibility=max(visibility,
            ns_optics_brightness(center+vec2(x,y)*pixel*2.));
    if(visibility<.005)return vec3(0.);
    vec2 axis=center-vec2(.5);
    vec2 delta=uv-center;
    float shafts=0.;
    for(int i=0;i<10;++i) {
        float t=(float(i)+.7)/10.;
        vec2 probe=uv-delta*t*.92;
        float nearSun=clamp(1.-length(probe-center)*4.,0.,1.);
        shafts+=ns_optics_brightness(probe)*nearSun*(1.-t*.43);
    }
    vec3 rays=shafts*.10*visibility*vec3(.91,.70,.45)*
        max(0.,sun_optics.y);
    vec2 ghosts[4]=vec2[4](center-axis*.72,center-axis*1.53,
                           center-axis*2.17,center-axis*2.7);
    float radii[4]=float[4](.038,.063,.023,.044);
    float strengths[4]=float[4](.17,.065,.14,.07);
    vec3 colors[4]=vec3[4](vec3(.25,.52,.82),vec3(.90,.32,.15),
                            vec3(.38,.82,.59),vec3(.60,.36,.88));
    vec3 flare=vec3(0.);
    for(int j=0;j<4;++j) {
        vec2 ellipse=(uv-ghosts[j])*vec2(viewport.x/max(viewport.y,1.),1.);
        float d=length(ellipse)/radii[j];
        flare+=colors[j]*exp(-d*d*2.8)*strengths[j];
    }
    vec2 streak=(uv-center)*vec2(1.,7.);
    flare+=vec3(.46,.60,.88)*exp(-dot(streak,streak)*13.)*.11;
    return rays+flare*visibility*max(0.,sun_optics.z);
}
)NS_SKY_SHADER";
} // namespace northstarcpp::shaders
