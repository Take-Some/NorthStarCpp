// NorthStar Engine official boot/logo three-pass GPU reveal.
// D3D12 engine.ui ABI v1: HLSL vs/ps, UI texture t0, sampler s0,
// 12 floats at b0 shared with Vulkan's push constant layout.
// The intro logo occupies the SECOND vertical half of the upload atlas;
// the background/UI stays in the FIRST half and is never distorted.
Texture2D ui_image : register(t0);
SamplerState linear_sampler : register(s0);
cbuffer UiHoverFx : register(b0) {
    float4 fxRect;     // normalized logo region x,y,w,h
    float4 fxMotion;   // time, card_progress, 20-ms RMS loudness, intro marker=8
    float4 fxConfig;   // onset #1, onset #2, layer flag, onset #3
};

struct Out { float4 pos:SV_Position;float2 uv:TEXCOORD0; };
Out vs(uint id:SV_VertexID) {
    Out o;
    o.uv=float2((id<<1)&2,id&2);
    o.pos=float4(o.uv.x*2.0-1.0,1.0-o.uv.y*2.0,0.0,1.0);
    return o;
}
float4 base_sample(float2 uv) {
    return ui_image.Sample(linear_sampler,float2(uv.x,uv.y*0.5));
}
float4 logo_sample(float2 uv) {
    float2 logoAtlas=float2(saturate(uv.x),0.5+saturate(uv.y)*0.5);
    logoAtlas.y=clamp(logoAtlas.y,0.50025,0.99975);
    return ui_image.Sample(linear_sampler,logoAtlas);
}
float4 reveal_logo(float2 uv,float4 base) {
    const float2 local=(uv-fxRect.xy)/fxRect.zw;
    // The background is unaffected, even when a wave passes over the logo.
    if(local.x<-0.12 || local.x>1.12 || local.y<-0.12 || local.y>1.12)
        return base;

    const float progress=saturate(fxMotion.y);
    const float loudness=saturate(fxMotion.z);
    const float3 audioStarts=float3(fxConfig.x,fxConfig.y,fxConfig.w);
    float passes=0.0;
    float wave=0.0;
    float distort=0.0;

    // Three separate radial-looking horizontal interference fronts.
    // Each front scans across the entire star-and-wordmark image.
    [unroll] for(int i=0;i<3;++i) {
        const float start=audioStarts[i];
        const float t=(progress-start)/0.115;
        const float active=step(0.0,t)*step(t,1.0);
        const float head=t*1.20-0.10;
        const float front=active*exp(-0.5*pow((local.x-head)/0.040,2.0));
        // Once each wave has crossed a pixel, its newly resolved detail stays.
        passes+=smoothstep(-0.018,0.025,head-local.x)*step(start,progress);
        wave+=front;
        distort+=front*sin(local.y*95.0+progress*62.0+float(i)*2.17)*
            (0.65+0.35*sqrt(loudness));
    }

    const float clarity=saturate(passes/3.0);
    // Initial image: diffuse, unfocused. One wave = sharper; two = clearer;
    // after the third wave: full unblurred definition.
    const float blurPx=25.0*pow(1.0-clarity,1.65);
    float rippleDist=0.0085*distort*(1.0-clarity*0.45);
    float2 sourceUV=uv+float2(
        rippleDist*fxRect.z,
        0.0019*wave*sin(local.x*47.0-progress*31.0)*fxRect.w);

    uint imageWidth=0,imageHeight=0;
    ui_image.GetDimensions(imageWidth,imageHeight);
    float2 atlasPixel=1.0/float2(max(1u,imageWidth),max(1u,imageHeight));
    float2 center=float2(saturate(sourceUV.x),0.5+0.5*saturate(sourceUV.y));
    // 5x5 separable binomial Gaussian kernel, 25 filtered GPU texture taps.
    // Samples stay in the isolated logo slice: the background never smears.
    float weights[5]={1.0,4.0,6.0,4.0,1.0};
    float4 blurred=0.0;
    [unroll] for(int y=-2;y<=2;++y) {
        [unroll] for(int x=-2;x<=2;++x) {
            float2 at=center+float2(float(x),float(y))*atlasPixel*
                blurPx*0.50;
            at.y=clamp(at.y,0.50025,0.99975);
            blurred+=ui_image.Sample(linear_sampler,at)*
                (weights[x+2]*weights[y+2]);
        }
    }
    blurred/=256.0;

    // Progressive light response, plus a narrow blue-white traveling crest.
    float gain=0.46+0.60*clarity+0.26*sqrt(loudness)+
        0.18*saturate(wave)*(0.55+0.45*sqrt(loudness));
    float3 logo=saturate(blurred.rgb*gain);
    float logoAlpha=saturate(blurred.a);
    return float4(saturate(base.rgb*(1.0-logoAlpha)+logo),
                  saturate(base.a+logoAlpha*(1.0-base.a)));
}
float4 ps(Out o):SV_Target {
    float4 rgba;
    if(fxMotion.w>7.5 && fxConfig.z>0.5) {
        return reveal_logo(o.uv,base_sample(o.uv));
    }
    if(fxConfig.z>0.5) {
        float4 base=base_sample(o.uv);
        float4 overlay=logo_sample(o.uv);
        rgba=float4(saturate(overlay.rgb+base.rgb*(1.0-overlay.a)),
                    saturate(overlay.a+base.a*(1.0-overlay.a)));
    } else {
        rgba=ui_image.Sample(linear_sampler,o.uv);
    }
    // Ordinary technology-credit cards retain a barely perceptible scanline,
    // avoiding random flashes, strong noise, or accidental audio coupling.
    float scan=0.987+0.013*sin(o.uv.y*760.0+fxMotion.x*1.4);
    float vignette=1.0-0.10*dot(o.uv-0.5,o.uv-0.5);
    rgba.rgb*=scan*vignette;
    return rgba;
}
