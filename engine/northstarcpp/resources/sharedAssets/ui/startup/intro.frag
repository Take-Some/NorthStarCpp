#version 450
// NorthStar startup three-ripple image reveal. Vulkan engine.ui ABI v1.
// Fragment-only override: native UI vertex stage and descriptor set unchanged.
// Logo isolated into the top/bottom-half atlas, background remains untouched.
layout(set=0,binding=0) uniform sampler2D ui_texture;
layout(push_constant) uniform UiConfig {
    vec4 rect;
    vec4 motion; // x seconds, y progress, z RMS loudness, w startup marker=8
    vec4 config; // x/y onset #1/#2, z layered, w onset #3
} fx;
layout(location=0) in vec2 out_uv;
layout(location=0) out vec4 out_color;

vec4 baseSample(vec2 uv) {
    return texture(ui_texture,vec2(uv.x,uv.y*.5));
}
vec4 logoSample(vec2 uv) {
    vec2 atlas=vec2(clamp(uv.x,0.,1.),.5+clamp(uv.y,0.,1.)*.5);
    atlas.y=clamp(atlas.y,.50025,.99975);
    return texture(ui_texture,atlas);
}
vec4 revealLogo(vec2 uv,vec4 base) {
    vec2 local=(uv-fx.rect.xy)/fx.rect.zw;
    if(local.x<-.12 || local.x>1.12 || local.y<-.12 || local.y>1.12)
        return base;
    float progress=clamp(fx.motion.y,0.,1.);
    float loudness=clamp(fx.motion.z,0.,1.);
    vec3 audioStarts=vec3(fx.config.x,fx.config.y,fx.config.w);
    float passes=0.;
    float wave=0.;
    float distort=0.;
    for(int i=0;i<3;++i) {
        float start=audioStarts[i];
        float t=(progress-start)/.115;
        float waveActive=step(0.,t)*step(t,1.);
        float head=t*1.20-.10;
        float front=waveActive*exp(-.5*pow((local.x-head)/.040,2.));
        passes+=smoothstep(-.018,.025,head-local.x)*step(start,progress);
        wave+=front;
        distort+=front*sin(local.y*95.+progress*62.+float(i)*2.17)*
            (.65+.35*sqrt(loudness));
    }
    float clarity=clamp(passes/3.,0.,1.);
    float blurPx=25.*pow(1.-clarity,1.65);
    float rippleDist=.0085*distort*(1.-clarity*.45);
    vec2 sourceUV=uv+vec2(rippleDist*fx.rect.z,
        .0019*wave*sin(local.x*47.-progress*31.)*fx.rect.w);

    ivec2 dimensions=textureSize(ui_texture,0);
    vec2 atlasPixel=1.0/vec2(max(dimensions,ivec2(1)));
    vec2 center=vec2(clamp(sourceUV.x,0.,1.),.5+.5*clamp(sourceUV.y,0.,1.));
    const float weights[5]=float[5](1.,4.,6.,4.,1.);
    vec4 blurred=vec4(0.);
    for(int y=-2;y<=2;++y) {
        for(int x=-2;x<=2;++x) {
            vec2 at=center+vec2(float(x),float(y))*atlasPixel*blurPx*.50;
            at.y=clamp(at.y,.50025,.99975);
            blurred+=texture(ui_texture,at)*(weights[x+2]*weights[y+2]);
        }
    }
    blurred/=256.;
    float gain=.46+.60*clarity+.26*sqrt(loudness)+
        .18*clamp(wave,0.,1.)*(.55+.45*sqrt(loudness));
    vec3 logo=clamp(blurred.rgb*gain,0.,1.);
    float alpha=clamp(blurred.a,0.,1.);
    return vec4(clamp(base.rgb*(1.-alpha)+logo,0.,1.),
                clamp(base.a+alpha*(1.-base.a),0.,1.));
}
void main() {
    vec4 rgba;
    if(fx.motion.w>7.5 && fx.config.z>.5) {
        out_color=revealLogo(out_uv,baseSample(out_uv));
        return;
    }
    if(fx.config.z>.5) {
        vec4 base=baseSample(out_uv);
        vec4 over=logoSample(out_uv);
        rgba=vec4(clamp(over.rgb+base.rgb*(1.-over.a),0.,1.),
                  clamp(over.a+base.a*(1.-over.a),0.,1.));
    } else {
        rgba=texture(ui_texture,out_uv);
    }
    float scan=.987+.013*sin(out_uv.y*760.+fx.motion.x*1.4);
    float vignette=1.-.10*dot(out_uv-.5,out_uv-.5);
    out_color=vec4(rgba.rgb*scan*vignette,rgba.a);
}
