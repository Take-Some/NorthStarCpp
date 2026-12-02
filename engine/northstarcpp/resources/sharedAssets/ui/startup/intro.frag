#version 450
// NorthStar cinematic studio intro, Vulkan.
layout(set=0,binding=0) uniform sampler2D ui_texture;
layout(push_constant) uniform UiConfig { vec4 rect; vec4 motion; vec4 config; } fx;
layout(location=0) in vec2 out_uv;
layout(location=0) out vec4 out_color;
float saturate(float v){return clamp(v,0.0,1.0);}
vec3 saturate(vec3 v){return clamp(v,vec3(0.0),vec3(1.0));}
vec4 baseSample(vec2 uv){return texture(ui_texture,vec2(uv.x,uv.y*0.5));}
vec4 logoSample(vec2 uv){
    // GPU-only subpixel transform: never re-rasterize moving glyphs.
    float opacity=1.0;
    if(fx.motion.w>11.5) {
        uv=(uv-vec2(0.5,0.5))/max(fx.rect.z,0.01)+vec2(0.5,0.5);
        opacity=saturate(fx.motion.y);
    }
    if(uv.x<0.0||uv.x>1.0||uv.y<0.0||uv.y>1.0)return vec4(0.0,0.0,0.0,0.0);
    vec2 at=vec2(uv.x,0.5+0.5*uv.y);
    at.y=clamp(at.y,0.50025,0.99975);
    return texture(ui_texture,at)*opacity;
}
// Shared optical model: three measured audio transients; no wall-clock noise.
// uv is in screen space. The glow is derived from the authored image's
// premultiplied radiance, not a separate synthetic white rectangle.
float sq(float v) { return v*v; }
// Causal continuous pulse: no jumps, flicker, or repeated frame noise.
float scorePulse(float seconds,float onset,float attack,float release) {
    float age=max(0.0,seconds-onset);
    return smoothstep(0.0,attack,age)*(1.0-smoothstep(attack,attack+release,age));
}
// Three later accents measured from the original spectral envelope.
// In nonstandard timelines the later cues follow normalized clip position.
vec4 opticalBlur(vec2 uv,vec2 r) {
    // Overlapping 5x5 Gaussian approximation avoids duplicate glyphs.
    vec4 sum=vec4(0.0,0.0,0.0,0.0);
    for(int y=-2;y<=2;++y) {
        float wy=(y==0?6.0:(abs(y)==1?4.0:1.0));
        for(int x=-2;x<=2;++x) {
            float wx=(x==0?6.0:(abs(x)==1?4.0:1.0));
            sum+=logoSample(uv+vec2(float(x),float(y))*r*0.5)*(wx*wy);
        }
    }
    return sum/256.0;
}
vec3 gradeBackground(vec3 rgb,vec2 uv,float exposure) {
    vec2 centered=(uv-vec2(0.5,0.48))*vec2(1.12,1.0);
    float vignette=1.0-0.46*smoothstep(0.18,0.78,length(centered));
    float luminance=dot(rgb,vec3(0.2126,0.7152,0.0722));
    vec3 graded=mix(vec3(luminance,luminance,luminance),rgb,0.82);
    return saturate(graded*vec3(0.91,0.98,1.05)*vignette*exposure);
}
// World-space participating medium; fixed-step Beer-Lambert integration.
vec3 spectrumFromMotion(vec4 motion) {
    if(motion.w<8.5)return vec3(motion.z,motion.z,motion.z);
    uint bits=uint(motion.x);
    return vec3(float(bits&255u),float((bits>>8u)&255u),float((bits>>16u)&255u))/255.0;
}
float viewportAspect(){
    ivec2 sz=textureSize(ui_texture,0); return float(sz.x)*2.0/max(float(sz.y),1.0);
}
float densityField(vec3 p) {
    vec3 q=p-vec3(0.25,0.08,1.7);
    vec3 ell=q*vec3(0.42,0.90,0.57);
    float filament=sin(q.x*2.9+q.y*4.3+sin(q.z*1.7)+sin(q.z*2.0+q.x*1.4)*0.48);
    float detail=sin(q.z*5.7-q.y*6.3+sin(q.x*4.8))*sin(q.x*5.1+q.z*3.1);
    // Nested, continuous filaments: fine structure without temporal noise.
    float fold=sin(q.x*3.7-q.z*2.1+sin(q.y*3.2));
    float ridge=pow(1.0-abs(sin(q.y*7.2+q.z*3.3+fold*1.3)),3.0);
    float veil=0.5+0.5*sin(q.z*1.5+q.x*0.9+q.y*1.9);
    return exp(-dot(ell,ell))*max(0.0,0.23+0.23*filament+0.12*detail+0.17*ridge+0.11*veil)*0.83;
}
vec3 nebulaRay(vec2 uv,float t,vec3 bands,float aspect) {
    // Quintic dolly easing: zero velocity and acceleration at endpoints.
    float move=t*t*t*(t*(t*6.0-15.0)+10.0);
    float arc=sin(move*3.14159265);
    // Single uninterrupted camera path: push in, arc, then settle.
    float arrive=smoothstep(0.0,0.24,t);
    float drift=smoothstep(0.23,0.68,t);
    float settle=smoothstep(0.68,1.0,t);
    vec3 camera=vec3(-0.72+0.48*arrive+0.48*drift-0.09*settle,
        0.12+0.20*arc,-3.8+0.76*arrive+0.48*drift-0.14*settle);
    vec3 forward=normalize(vec3(0.18,0.08,1.7)-camera);
    vec3 right=normalize(cross(vec3(0.0,1.0,0.0),forward));
    vec3 up=cross(forward,right);
    vec2 film=(uv-vec2(0.5,0.5))*vec2(aspect,1.0);
    vec3 ray=normalize(forward+right*film.x*0.94-up*film.y*0.94);
    float seconds=t*12.3;
    float ignition=scorePulse(seconds,1.94,0.22,1.6);
    float second=scorePulse(seconds,4.10,0.20,1.05);
    float apex=scorePulse(seconds,5.72,0.34,1.40);
    float echo=scorePulse(seconds,7.08,0.24,1.12);
    float coda=1.0-smoothstep(8.0,11.8,seconds);
    // Scattering source moves in WORLD space, never across the glyph UVs.
    vec3 keyLight=vec3(-0.48+1.05*drift,0.25+0.24*arc,1.7);
    vec3 rimLight=vec3(0.65-0.95*drift,-0.18,2.7);
    vec3 radiance=vec3(0.0013,0.0020,0.0055);
    float trans=1.0;
    const float ds=0.48;
    for(int i=0;i<16;++i) {
        vec3 p=camera+ray*(0.85+(float(i)+0.5)*ds);
        float d=densityField(p);
        vec3 light=p-keyLight;
        vec3 rim=p-rimLight;
        float irradiance=1.0/(0.52+dot(light,light));
        float rimIrradiance=1.0/(0.85+dot(rim,rim));
        // Anisotropic forward scattering gives depth and a soft light shaft.
        float cosTheta=dot(normalize(light+vec3(0.0001,0.0,0.0)),ray);
        float forwardScatter=0.48+0.52*sq(0.5+0.5*cosTheta);
        float opacity=1.0-exp(-d*ds);
        float warm=saturate(0.37+0.37*sin(p.x*1.1+p.z*0.9));
        vec3 scattering=mix(vec3(0.027,0.085,0.24),vec3(0.24,0.067,0.13),warm);
        vec3 lit=scattering*(0.28+0.46*irradiance+0.22*bands.x+0.20*bands.y);
        lit+=vec3(0.035,0.14,0.32)*irradiance*forwardScatter*
            (0.11+0.50*ignition+0.22*second+0.42*apex)*coda;
        lit+=vec3(0.23,0.085,0.028)*rimIrradiance*
            (0.06+0.30*apex+0.20*echo)*coda;
        radiance+=trans*opacity*lit;
        trans*=1.0-opacity;
    }
    return radiance;
}
// Two-point shutter integration of the moving 3D camera (1/48s at 4.3s).
vec3 cinematicVolume(vec2 uv,float t,vec3 bands,float aspect) {
    float previous=max(0.0,t-0.001694);
    vec3 light=0.5*(nebulaRay(uv,t,bands,aspect)+nebulaRay(uv,previous,bands,aspect));
    return sqrt(max(light,vec3(0.0,0.0,0.0)));
}
// Cinematic V8: float radiance, three energy-normalized optical lobes,
 // soft-knee extraction, authored exposure and filmic display transform.
 // This is an inline optical convolution, not an FP16 render-target pyramid.
vec3 logoLinear(vec4 p) {
    float a=saturate(p.a);
    return pow(saturate(p.rgb/max(a,0.0001)),vec3(2.2,2.2,2.2))*a;
}
vec3 bloomSource(vec2 uv,float emitter,float threshold) {
    vec3 c=logoLinear(logoSample(uv))*emitter;
    float l=dot(c,vec3(.2126,.7152,.0722));
    float knee=max(.001,threshold*.5);
    float soft=clamp(l-threshold+knee,0.0,2.0*knee);
    soft=soft*soft/(4.0*knee+.0001);
    return c*(max(l-threshold,soft)/max(l,.0001));
}
vec3 bloomLobe(vec2 uv,vec2 r,float emitter,float threshold) {
    // Normalized 9-tap ring kernel; thresholds suppress dark glyph halos.
    vec3 c=bloomSource(uv,emitter,threshold)*.20;
    c+=(bloomSource(uv+vec2(r.x,0),emitter,threshold)+
        bloomSource(uv-vec2(r.x,0),emitter,threshold)+
        bloomSource(uv+vec2(0,r.y),emitter,threshold)+
        bloomSource(uv-vec2(0,r.y),emitter,threshold))*.12;
    c+=(bloomSource(uv+r*.7071,emitter,threshold)+
        bloomSource(uv-r*.7071,emitter,threshold)+
        bloomSource(uv+vec2(r.x,-r.y)*.7071,emitter,threshold)+
        bloomSource(uv+vec2(-r.x,r.y)*.7071,emitter,threshold))*.08;
    return c;
}
vec3 anamorphicBloom(vec2 uv,float aspect,float emitter,float threshold) {
    float dx=.032/max(aspect,0.1);
    vec3 sum=vec3(0,0,0);
    for(int i=1;i<=4;++i) {
        float x=float(i)*dx;
        float w=(5.0-float(i))*.05;
        sum+=(bloomSource(uv+vec2(x,0),emitter,threshold)+
              bloomSource(uv-vec2(x,0),emitter,threshold))*w;
    }
    return sum;
}
vec3 filmicDisplay(vec3 c) {
    c=max(c,vec3(0,0,0));
    // Luminance shoulder rather than per-channel clipping: retain hue.
    float l=dot(c,vec3(.2126,.7152,.0722));
    float mapped=(l*(2.51*l+.03))/(l*(2.43*l+.59)+.14);
    c=c*(saturate(mapped)/max(l,.0001));
    // Compress extreme chroma toward luminance before display conversion.
    float peak=max(c.r,max(c.g,c.b));
    if(peak>1.0)c=mix(vec3(mapped,mapped,mapped),c,
        saturate((1.0-mapped)/max(peak-mapped,.0001)));
    c=saturate(c);
    return mix(c*12.92,1.055*pow(c,vec3(1.0/2.4,1.0/2.4,1.0/2.4))-.055,
        step(vec3(.0031308,.0031308,.0031308),c));
}
vec4 cinematicLogo(vec2 uv,vec4 background,vec4 motion,vec4 config,vec4 rect) {
    float progress=saturate(motion.y);
    if(motion.w>11.5)progress=saturate(rect.w/max(rect.y,0.001));
    float globalTime=rect.w;
    float globalVisibility=rect.x;
    float clipSeconds=motion.w>10.5?max(rect.y,0.001):4.3;
    if(motion.w>10.5)rect=vec4(.13,.19,.74,.62);
    float energy=saturate(motion.z);
    vec3 bands=spectrumFromMotion(motion);
    vec3 starts=vec3(config.x,config.y,config.w);
    // The luminous star is above the wordmark in the original YTD.
    vec2 origin=vec2(rect.x+rect.z*0.5,rect.y+rect.w*0.405);
    vec2 radial=(uv-origin)/vec2(max(rect.z*0.56,0.1),max(rect.w*0.74,0.1));
    float distanceFromStar=length(radial);
    float clarity=0.0;
    float front=0.0;
    float impulse=0.0;
    for(int i=0;i<3;++i) {
        float age=(progress-starts[i])*clipSeconds/0.4515;
        float enabled=smoothstep(0.0,0.12,age);
        float radius=age*1.75;
        float strength=(0.22+0.39*float(i));
        clarity+=enabled*smoothstep(-0.09,0.10,radius-distanceFromStar);
        front+=enabled*(1.0-smoothstep(0.85,1.30,age))*strength*
            exp(-0.5*sq((distanceFromStar-radius)/0.18));
        impulse+=enabled*strength*exp(-max(age,0.0)*3.6);
    }
    clarity=saturate(clarity/3.0);
    front=saturate(front);
    impulse=saturate(impulse);
    // No UV displacement: audio changes light, never glyph geometry.
    float blur=pow(1.0-clarity,1.65)*(1.0-0.15*bands.z);
    vec4 sharp=logoSample(uv);
    // The crescendo changes exposure, not random flicker. Preserve readable type.
    // A soft traveling highlight follows the third onset, and a later
    // continuous cinematic arc traverses the metal without moving it.
    float seconds=progress*clipSeconds;
    float sweepAge=(seconds-starts.z*clipSeconds)/1.65;
    float sweepGate=smoothstep(0.0,0.16,sweepAge)*(1.0-smoothstep(0.80,1.0,sweepAge));
    float sweep=exp(-sq((uv.x-(-0.25+1.5*sweepAge)+0.28*(uv.y-0.5))/0.13))*sweepGate;
    float holdAge=saturate((seconds-3.0)/max(clipSeconds-4.4,0.5));
    float holdGate=sin(holdAge*3.14159265);
    float holdLight=exp(-sq((uv.x-(1.18-1.36*holdAge)-0.18*(uv.y-0.5))/0.28))*holdGate;
    float second=scorePulse(seconds,4.10*clipSeconds/12.3,0.16,0.92);
    float apex=scorePulse(seconds,5.72*clipSeconds/12.3,0.28,1.36);
    float echo=scorePulse(seconds,7.08*clipSeconds/12.3,0.18,1.02);
    float coda=1.0-smoothstep(8.0*clipSeconds/12.3,11.8*clipSeconds/12.3,seconds);
    // Two different highlight paths, locked to later spectral attacks.
    float secondAge=saturate((seconds-4.10*clipSeconds/12.3)/1.10);
    float apexAge=saturate((seconds-5.72*clipSeconds/12.3)/1.64);
    float silver=second*exp(-sq((uv.x+0.42*(uv.y-0.5)-(1.15-1.30*secondAge))/0.16));
    float gold=apex*exp(-sq((uv.x-0.34*(uv.y-0.5)-(-0.15+1.30*apexAge))/0.24));
    float gain=0.18+0.82*clarity+0.055*sqrt(energy)+0.07*front+
        0.045*bands.y*(1.0-clarity)+0.17*sweep+0.075*holdLight+
        0.20*silver+0.25*gold+0.07*echo*bands.y;
    if(motion.w>11.5) {
        // Readability-first optical grading: the wordmark is sampled once,
        // in focus. Diffusion is behind it, never additive over its face.
        float ignition=scorePulse(seconds,starts.z*clipSeconds,.18,1.35);
        float opening=smoothstep(0.0,starts.z*clipSeconds+.35,seconds);
        float ev=-.65+.42*opening+.10*ignition+.06*second+
            .12*apex+.04*echo-.60*(1.0-coda);
        float exposure=exp2(ev);
        float aspect=max(viewportAspect(),.1);
        float emitter=1.10+.44*clarity+.18*bands.x+.15*ignition+.19*apex;
        // Fine halation is confined to a few pixels at 1080p.
        // No displaced wordmark, wide sparse taps, or anamorphic glyph copies.
        vec3 core=bloomLobe(uv,vec2(.0018/aspect,.0018),emitter,.85);
        vec3 body=bloomLobe(uv,vec2(.004/aspect,.004),emitter,.75);
        vec3 cool=vec3(.48,.72,1.0), amber=vec3(1.0,.73,.43);
        vec3 tint=mix(cool,amber,saturate(.30*apex+.30*gold));
        float coreWeight=.035+.022*bands.z+.025*second;
        float bodyWeight=.024+.016*bands.y+.025*ignition+.027*apex;
        vec3 halo=(core*coreWeight+body*bodyWeight)*tint*coda;
        // Smooth, non-text-shaped environmental glow. Its strength follows
        // the same score, but its silhouette cannot duplicate the lettering.
        vec2 field=(uv-vec2(.5,.45))*vec2(aspect,1.0);
        float wide=exp(-dot(field,field)/.085);
        float beam=exp(-sq(field.y/.038)-sq(field.x/.43));
        halo+=tint*(wide*(.003+.006*ignition+.006*apex)+
             beam*(.001+.002*second+.003*apex))*motion.y*coda;
        float hPeak=max(halo.r,max(halo.g,halo.b));
        halo*=min(1.0,.025/max(hPeak,.0001));
        vec3 volume=cinematicVolume(uv,saturate(globalTime/clipSeconds),bands,aspect);
        vec3 bg=volume*volume;
        float bgL=dot(bg,vec3(.2126,.7152,.0722));
        float lightGrade=smoothstep(.012,.13,bgL);
        vec3 grade=mix(vec3(.74,.87,1.18),vec3(1.02,.99,.96),lightGrade);
        grade=mix(grade,vec3(1.16,.99,.82),.16*apex*lightGrade);
        float vignette=1.0-.48*smoothstep(.20,.84,length((uv-vec2(.5,.48))*vec2(1.12,1.0)));
        bg*=grade*vignette*(.76+.24*bands.y)*(1.40+1.80*(1.0-opening));
        // Gentle focus-independent reveal: no convolution mixed into glyphs.
        float reveal=.40+.60*clarity;
        float alpha=saturate(sharp.a)*reveal;
        float faceGain=1.03+.10*opening+.045*bands.y+
            .08*sweep+.07*silver+.08*gold;
        vec3 surface=logoLinear(sharp)*reveal*faceGain;
        vec3 radiance=((bg+halo)*(1.0-alpha)+surface)*exposure;
        return vec4(filmicDisplay(radiance)*globalVisibility,1.0);
    }
    vec4 soft=opticalBlur(uv,vec2(0.021,0.036)*blur);
    vec4 detail=mix(soft,sharp,smoothstep(0.48,1.0,clarity));
    vec4 bloom=opticalBlur(uv,vec2(0.020,0.035));
    // Source-derived anisotropic lens scatter. Every tap comes from the
    // logo atlas; there is no fabricated flare texture or flash.
    vec3 streak=(
        logoSample(uv+vec2(0.026,0.0)).rgb+
        logoSample(uv-vec2(0.026,0.0)).rgb)*0.25+
        (logoSample(uv+vec2(0.055,0.0)).rgb+
         logoSample(uv-vec2(0.055,0.0)).rgb)*0.10+
        bloom.rgb*0.30;
    float glowGain=0.055+0.085*sqrt(energy)+0.50*impulse+0.21*front+
        0.12*bands.x+0.10*sweep+0.045*holdLight;
    vec3 cool=vec3(0.38,0.65,1.0);
    vec3 warm=vec3(1.0,0.72,0.40);
    vec3 tint=mix(cool,vec3(0.86,0.91,1.0),saturate(0.52*sweep+0.22*bands.z+0.50*silver));
    tint=mix(tint,warm,saturate(0.57*gold+0.14*apex));
    vec3 glow=(bloom.rgb*0.82+streak*(0.13+0.25*impulse+0.19*bands.z+0.18*apex))*
        tint*(glowGain+0.11*second+0.19*apex+0.07*echo)*coda;
    // Logo-derived edge light: preserve actual alpha and all glyph geometry.
    vec4 edge=logoSample(uv+vec2(0.0015,-0.0015));
    float rimEdge=max(0.0,sharp.a-edge.a);
    detail.rgb+=rimEdge*mix(cool,warm,gold)*(.08+.22*silver+.25*gold);
    vec3 base=gradeBackground(background.rgb,uv,
        0.52+0.36*clarity+0.12*sqrt(energy));
    if(motion.w>8.5) {
        vec3 volume=cinematicVolume(uv,motion.w>10.5?saturate(globalTime/clipSeconds):progress,bands,viewportAspect());
        base=gradeBackground(volume,uv,0.86+0.14*bands.y);
        if(motion.w>10.5)base=background.rgb+base*(1.0-background.a);
    }
    float alpha=saturate(detail.a);
    vec3 combined=base*(1.0-alpha)+detail.rgb*gain;
    // Approximate linear optical energy addition with a soft shoulder.
    vec3 radiance=combined*combined+glow*glow+0.65*combined*glow;
    radiance=radiance/(1.0+0.22*radiance);
    combined=sqrt(max(radiance,vec3(0.0,0.0,0.0)));
    if(motion.w>10.5)return vec4(saturate(combined)*globalVisibility,1.0);
    return vec4(saturate(combined),saturate(background.a+alpha*(1.0-background.a)));
}

void main(){
    if(fx.motion.w>9.5 && fx.motion.w<10.5) {
        vec4 overlay=texture(ui_texture,out_uv);
        vec3 bands=spectrumFromMotion(fx.motion);
        vec3 volume=cinematicVolume(out_uv,saturate(fx.rect.w/12.3),bands,viewportAspect()*0.5);
        vec3 base=gradeBackground(volume,out_uv,0.86+0.14*bands.y);
        vec3 combined=overlay.rgb+base*(1.0-overlay.a);
        out_color=vec4(saturate(combined)*fx.rect.x,1.0);
        return;
    }
    if(fx.motion.w>7.5 && fx.config.z>0.5) {
        out_color=cinematicLogo(out_uv,baseSample(out_uv),fx.motion,fx.config,fx.rect);
        return;
    }
    vec4 rgba=texture(ui_texture,out_uv);
    if(fx.config.z>0.5) {
        vec4 base=baseSample(out_uv),over=logoSample(out_uv);
        rgba=vec4(saturate(over.rgb+base.rgb*(1.0-over.a)),
                  saturate(over.a+base.a*(1.0-over.a)));
    }
    out_color=vec4(gradeBackground(rgba.rgb,out_uv,0.98),rgba.a);
}
