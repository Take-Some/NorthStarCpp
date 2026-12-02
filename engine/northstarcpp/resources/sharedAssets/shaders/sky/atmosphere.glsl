// NorthStar Engine Sky (Vulkan) вЂ” canonical global physically based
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
