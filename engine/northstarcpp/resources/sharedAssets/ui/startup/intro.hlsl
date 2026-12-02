// NorthStar cinematic studio intro — native UI ABI v1, D3D12.
Texture2D ui_image : register(t0);
SamplerState linear_sampler : register(s0);
cbuffer UiHoverFx : register(b0) { float4 fxRect; float4 fxMotion; float4 fxConfig; };
struct Out { float4 pos:SV_Position; float2 uv:TEXCOORD0; };
Out vs(uint id:SV_VertexID) {
    Out o; o.uv=float2((id<<1)&2,id&2);
    o.pos=float4(o.uv.x*2.0-1.0,1.0-o.uv.y*2.0,0.0,1.0); return o;
}
float4 baseSample(float2 uv) { return ui_image.Sample(linear_sampler,float2(uv.x,uv.y*0.5)); }
float4 logoSample(float2 uv) {
    // GPU-only subpixel transform: never re-rasterize moving glyphs.
    float opacity=1.0;
    if(fxMotion.w>11.5) {
        uv=(uv-float2(0.5,0.5))/max(fxRect.z,0.01)+float2(0.5,0.5);
        opacity=saturate(fxMotion.y);
    }
    if(uv.x<0.0||uv.x>1.0||uv.y<0.0||uv.y>1.0)return float4(0.0,0.0,0.0,0.0);
    float2 at=float2(uv.x,0.5+0.5*uv.y);
    at.y=clamp(at.y,0.50025,0.99975);
    return ui_image.Sample(linear_sampler,at)*opacity;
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
float4 opticalBlur(float2 uv,float2 r) {
    // Overlapping 5x5 Gaussian approximation avoids duplicate glyphs.
    float4 sum=float4(0.0,0.0,0.0,0.0);
    for(int y=-2;y<=2;++y) {
        float wy=(y==0?6.0:(abs(y)==1?4.0:1.0));
        for(int x=-2;x<=2;++x) {
            float wx=(x==0?6.0:(abs(x)==1?4.0:1.0));
            sum+=logoSample(uv+float2(float(x),float(y))*r*0.5)*(wx*wy);
        }
    }
    return sum/256.0;
}
float3 gradeBackground(float3 rgb,float2 uv,float exposure) {
    float2 centered=(uv-float2(0.5,0.48))*float2(1.12,1.0);
    float vignette=1.0-0.46*smoothstep(0.18,0.78,length(centered));
    float luminance=dot(rgb,float3(0.2126,0.7152,0.0722));
    float3 graded=lerp(float3(luminance,luminance,luminance),rgb,0.82);
    return saturate(graded*float3(0.91,0.98,1.05)*vignette*exposure);
}
// World-space participating medium; fixed-step Beer-Lambert integration.
float3 spectrumFromMotion(float4 motion) {
    if(motion.w<8.5)return float3(motion.z,motion.z,motion.z);
    uint bits=uint(motion.x);
    return float3(float(bits&255u),float((bits>>8u)&255u),float((bits>>16u)&255u))/255.0;
}
float viewportAspect(){
    uint w,h;ui_image.GetDimensions(w,h);
    return float(w)*2.0/max(float(h),1.0);
}
float densityField(float3 p) {
    float3 q=p-float3(0.25,0.08,1.7);
    float3 ell=q*float3(0.42,0.90,0.57);
    float filament=sin(q.x*2.9+q.y*4.3+sin(q.z*1.7)+sin(q.z*2.0+q.x*1.4)*0.48);
    float detail=sin(q.z*5.7-q.y*6.3+sin(q.x*4.8))*sin(q.x*5.1+q.z*3.1);
    // Nested, continuous filaments: fine structure without temporal noise.
    float fold=sin(q.x*3.7-q.z*2.1+sin(q.y*3.2));
    float ridge=pow(1.0-abs(sin(q.y*7.2+q.z*3.3+fold*1.3)),3.0);
    float veil=0.5+0.5*sin(q.z*1.5+q.x*0.9+q.y*1.9);
    return exp(-dot(ell,ell))*max(0.0,0.23+0.23*filament+0.12*detail+0.17*ridge+0.11*veil)*0.83;
}
float3 nebulaRay(float2 uv,float t,float3 bands,float aspect) {
    // Quintic dolly easing: zero velocity and acceleration at endpoints.
    float move=t*t*t*(t*(t*6.0-15.0)+10.0);
    float arc=sin(move*3.14159265);
    // Single uninterrupted camera path: push in, arc, then settle.
    float arrive=smoothstep(0.0,0.24,t);
    float drift=smoothstep(0.23,0.68,t);
    float settle=smoothstep(0.68,1.0,t);
    float3 camera=float3(-0.72+0.48*arrive+0.48*drift-0.09*settle,
        0.12+0.20*arc,-3.8+0.76*arrive+0.48*drift-0.14*settle);
    float3 forward=normalize(float3(0.18,0.08,1.7)-camera);
    float3 right=normalize(cross(float3(0.0,1.0,0.0),forward));
    float3 up=cross(forward,right);
    float2 film=(uv-float2(0.5,0.5))*float2(aspect,1.0);
    float3 ray=normalize(forward+right*film.x*0.94-up*film.y*0.94);
    float seconds=t*12.3;
    float ignition=scorePulse(seconds,1.94,0.22,1.6);
    float second=scorePulse(seconds,4.10,0.20,1.05);
    float apex=scorePulse(seconds,5.72,0.34,1.40);
    float echo=scorePulse(seconds,7.08,0.24,1.12);
    float coda=1.0-smoothstep(8.0,11.8,seconds);
    // Scattering source moves in WORLD space, never across the glyph UVs.
    float3 keyLight=float3(-0.48+1.05*drift,0.25+0.24*arc,1.7);
    float3 rimLight=float3(0.65-0.95*drift,-0.18,2.7);
    float3 radiance=float3(0.0013,0.0020,0.0055);
    float trans=1.0;
    const float ds=0.48;
    for(int i=0;i<16;++i) {
        float3 p=camera+ray*(0.85+(float(i)+0.5)*ds);
        float d=densityField(p);
        float3 light=p-keyLight;
        float3 rim=p-rimLight;
        float irradiance=1.0/(0.52+dot(light,light));
        float rimIrradiance=1.0/(0.85+dot(rim,rim));
        // Anisotropic forward scattering gives depth and a soft light shaft.
        float cosTheta=dot(normalize(light+float3(0.0001,0.0,0.0)),ray);
        float forwardScatter=0.48+0.52*sq(0.5+0.5*cosTheta);
        float opacity=1.0-exp(-d*ds);
        float warm=saturate(0.37+0.37*sin(p.x*1.1+p.z*0.9));
        float3 scattering=lerp(float3(0.027,0.085,0.24),float3(0.24,0.067,0.13),warm);
        float3 lit=scattering*(0.28+0.46*irradiance+0.22*bands.x+0.20*bands.y);
        lit+=float3(0.035,0.14,0.32)*irradiance*forwardScatter*
            (0.11+0.50*ignition+0.22*second+0.42*apex)*coda;
        lit+=float3(0.23,0.085,0.028)*rimIrradiance*
            (0.06+0.30*apex+0.20*echo)*coda;
        radiance+=trans*opacity*lit;
        trans*=1.0-opacity;
    }
    return radiance;
}
// Two-point shutter integration of the moving 3D camera (1/48s at 4.3s).
float3 cinematicVolume(float2 uv,float t,float3 bands,float aspect) {
    float previous=max(0.0,t-0.001694);
    float3 light=0.5*(nebulaRay(uv,t,bands,aspect)+nebulaRay(uv,previous,bands,aspect));
    return sqrt(max(light,float3(0.0,0.0,0.0)));
}
// Cinematic V8: float radiance, three energy-normalized optical lobes,
 // soft-knee extraction, authored exposure and filmic display transform.
 // This is an inline optical convolution, not an FP16 render-target pyramid.
float3 logoLinear(float4 p) {
    float a=saturate(p.a);
    return pow(saturate(p.rgb/max(a,0.0001)),float3(2.2,2.2,2.2))*a;
}
float3 bloomSource(float2 uv,float emitter,float threshold) {
    float3 c=logoLinear(logoSample(uv))*emitter;
    float l=dot(c,float3(.2126,.7152,.0722));
    float knee=max(.001,threshold*.5);
    float soft=clamp(l-threshold+knee,0.0,2.0*knee);
    soft=soft*soft/(4.0*knee+.0001);
    return c*(max(l-threshold,soft)/max(l,.0001));
}
float3 bloomLobe(float2 uv,float2 r,float emitter,float threshold) {
    // Normalized 9-tap ring kernel; thresholds suppress dark glyph halos.
    float3 c=bloomSource(uv,emitter,threshold)*.20;
    c+=(bloomSource(uv+float2(r.x,0),emitter,threshold)+
        bloomSource(uv-float2(r.x,0),emitter,threshold)+
        bloomSource(uv+float2(0,r.y),emitter,threshold)+
        bloomSource(uv-float2(0,r.y),emitter,threshold))*.12;
    c+=(bloomSource(uv+r*.7071,emitter,threshold)+
        bloomSource(uv-r*.7071,emitter,threshold)+
        bloomSource(uv+float2(r.x,-r.y)*.7071,emitter,threshold)+
        bloomSource(uv+float2(-r.x,r.y)*.7071,emitter,threshold))*.08;
    return c;
}
float3 anamorphicBloom(float2 uv,float aspect,float emitter,float threshold) {
    float dx=.032/max(aspect,0.1);
    float3 sum=float3(0,0,0);
    for(int i=1;i<=4;++i) {
        float x=float(i)*dx;
        float w=(5.0-float(i))*.05;
        sum+=(bloomSource(uv+float2(x,0),emitter,threshold)+
              bloomSource(uv-float2(x,0),emitter,threshold))*w;
    }
    return sum;
}
float3 filmicDisplay(float3 c) {
    c=max(c,float3(0,0,0));
    // Luminance shoulder rather than per-channel clipping: retain hue.
    float l=dot(c,float3(.2126,.7152,.0722));
    float mapped=(l*(2.51*l+.03))/(l*(2.43*l+.59)+.14);
    c=c*(saturate(mapped)/max(l,.0001));
    // Compress extreme chroma toward luminance before display conversion.
    float peak=max(c.r,max(c.g,c.b));
    if(peak>1.0)c=lerp(float3(mapped,mapped,mapped),c,
        saturate((1.0-mapped)/max(peak-mapped,.0001)));
    c=saturate(c);
    return lerp(c*12.92,1.055*pow(c,float3(1.0/2.4,1.0/2.4,1.0/2.4))-.055,
        step(float3(.0031308,.0031308,.0031308),c));
}
float4 cinematicLogo(float2 uv,float4 background,float4 motion,float4 config,float4 rect) {
    float progress=saturate(motion.y);
    if(motion.w>11.5)progress=saturate(rect.w/max(rect.y,0.001));
    float globalTime=rect.w;
    float globalVisibility=rect.x;
    float clipSeconds=motion.w>10.5?max(rect.y,0.001):4.3;
    if(motion.w>10.5)rect=float4(.13,.19,.74,.62);
    float energy=saturate(motion.z);
    float3 bands=spectrumFromMotion(motion);
    float3 starts=float3(config.x,config.y,config.w);
    // The luminous star is above the wordmark in the original YTD.
    float2 origin=float2(rect.x+rect.z*0.5,rect.y+rect.w*0.405);
    float2 radial=(uv-origin)/float2(max(rect.z*0.56,0.1),max(rect.w*0.74,0.1));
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
    float4 sharp=logoSample(uv);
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
        float3 core=bloomLobe(uv,float2(.0018/aspect,.0018),emitter,.85);
        float3 body=bloomLobe(uv,float2(.004/aspect,.004),emitter,.75);
        float3 cool=float3(.48,.72,1.0), amber=float3(1.0,.73,.43);
        float3 tint=lerp(cool,amber,saturate(.30*apex+.30*gold));
        float coreWeight=.035+.022*bands.z+.025*second;
        float bodyWeight=.024+.016*bands.y+.025*ignition+.027*apex;
        float3 halo=(core*coreWeight+body*bodyWeight)*tint*coda;
        // Smooth, non-text-shaped environmental glow. Its strength follows
        // the same score, but its silhouette cannot duplicate the lettering.
        float2 field=(uv-float2(.5,.45))*float2(aspect,1.0);
        float wide=exp(-dot(field,field)/.085);
        float beam=exp(-sq(field.y/.038)-sq(field.x/.43));
        halo+=tint*(wide*(.003+.006*ignition+.006*apex)+
             beam*(.001+.002*second+.003*apex))*motion.y*coda;
        float hPeak=max(halo.r,max(halo.g,halo.b));
        halo*=min(1.0,.025/max(hPeak,.0001));
        float3 volume=cinematicVolume(uv,saturate(globalTime/clipSeconds),bands,aspect);
        float3 bg=volume*volume;
        float bgL=dot(bg,float3(.2126,.7152,.0722));
        float lightGrade=smoothstep(.012,.13,bgL);
        float3 grade=lerp(float3(.74,.87,1.18),float3(1.02,.99,.96),lightGrade);
        grade=lerp(grade,float3(1.16,.99,.82),.16*apex*lightGrade);
        float vignette=1.0-.48*smoothstep(.20,.84,length((uv-float2(.5,.48))*float2(1.12,1.0)));
        bg*=grade*vignette*(.76+.24*bands.y)*(1.40+1.80*(1.0-opening));
        // Gentle focus-independent reveal: no convolution mixed into glyphs.
        float reveal=.40+.60*clarity;
        float alpha=saturate(sharp.a)*reveal;
        float faceGain=1.03+.10*opening+.045*bands.y+
            .08*sweep+.07*silver+.08*gold;
        float3 surface=logoLinear(sharp)*reveal*faceGain;
        float3 radiance=((bg+halo)*(1.0-alpha)+surface)*exposure;
        return float4(filmicDisplay(radiance)*globalVisibility,1.0);
    }
    float4 soft=opticalBlur(uv,float2(0.021,0.036)*blur);
    float4 detail=lerp(soft,sharp,smoothstep(0.48,1.0,clarity));
    float4 bloom=opticalBlur(uv,float2(0.020,0.035));
    // Source-derived anisotropic lens scatter. Every tap comes from the
    // logo atlas; there is no fabricated flare texture or flash.
    float3 streak=(
        logoSample(uv+float2(0.026,0.0)).rgb+
        logoSample(uv-float2(0.026,0.0)).rgb)*0.25+
        (logoSample(uv+float2(0.055,0.0)).rgb+
         logoSample(uv-float2(0.055,0.0)).rgb)*0.10+
        bloom.rgb*0.30;
    float glowGain=0.055+0.085*sqrt(energy)+0.50*impulse+0.21*front+
        0.12*bands.x+0.10*sweep+0.045*holdLight;
    float3 cool=float3(0.38,0.65,1.0);
    float3 warm=float3(1.0,0.72,0.40);
    float3 tint=lerp(cool,float3(0.86,0.91,1.0),saturate(0.52*sweep+0.22*bands.z+0.50*silver));
    tint=lerp(tint,warm,saturate(0.57*gold+0.14*apex));
    float3 glow=(bloom.rgb*0.82+streak*(0.13+0.25*impulse+0.19*bands.z+0.18*apex))*
        tint*(glowGain+0.11*second+0.19*apex+0.07*echo)*coda;
    // Logo-derived edge light: preserve actual alpha and all glyph geometry.
    float4 edge=logoSample(uv+float2(0.0015,-0.0015));
    float rimEdge=max(0.0,sharp.a-edge.a);
    detail.rgb+=rimEdge*lerp(cool,warm,gold)*(.08+.22*silver+.25*gold);
    float3 base=gradeBackground(background.rgb,uv,
        0.52+0.36*clarity+0.12*sqrt(energy));
    if(motion.w>8.5) {
        float3 volume=cinematicVolume(uv,motion.w>10.5?saturate(globalTime/clipSeconds):progress,bands,viewportAspect());
        base=gradeBackground(volume,uv,0.86+0.14*bands.y);
        if(motion.w>10.5)base=background.rgb+base*(1.0-background.a);
    }
    float alpha=saturate(detail.a);
    float3 combined=base*(1.0-alpha)+detail.rgb*gain;
    // Approximate linear optical energy addition with a soft shoulder.
    float3 radiance=combined*combined+glow*glow+0.65*combined*glow;
    radiance=radiance/(1.0+0.22*radiance);
    combined=sqrt(max(radiance,float3(0.0,0.0,0.0)));
    if(motion.w>10.5)return float4(saturate(combined)*globalVisibility,1.0);
    return float4(saturate(combined),saturate(background.a+alpha*(1.0-background.a)));
}

float4 ps(Out o):SV_Target {
    if(fxMotion.w>9.5 && fxMotion.w<10.5) {
        float4 overlay=ui_image.Sample(linear_sampler,o.uv);
        float3 bands=spectrumFromMotion(fxMotion);
        // Single atlas for credits; preserve premultiplied typography.
        float3 volume=cinematicVolume(o.uv,saturate(fxRect.w/12.3),bands,viewportAspect()*0.5);
        float3 base=gradeBackground(volume,o.uv,0.86+0.14*bands.y);
        float3 combined=overlay.rgb+base*(1.0-overlay.a);
        return float4(saturate(combined)*fxRect.x,1.0);
    }
    if(fxMotion.w>7.5 && fxConfig.z>0.5)
        return cinematicLogo(o.uv,baseSample(o.uv),fxMotion,fxConfig,fxRect);
    float4 rgba=ui_image.Sample(linear_sampler,o.uv);
    if(fxConfig.z>0.5) {
        float4 base=baseSample(o.uv),over=logoSample(o.uv);
        rgba=float4(saturate(over.rgb+base.rgb*(1.0-over.a)),
                    saturate(over.a+base.a*(1.0-over.a)));
    }
    return float4(gradeBackground(rgba.rgb,o.uv,0.98),rgba.a);
}
