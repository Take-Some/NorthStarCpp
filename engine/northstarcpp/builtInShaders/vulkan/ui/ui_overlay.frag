#version 450
// Generic engine UI compositor: game-specific shader supplied via VFS.
layout(set=0,binding=0) uniform sampler2D ui_texture;
layout(push_constant) uniform UiConfig {
    vec4 rect;
    vec4 motion;
    vec4 config;
} fx;
layout(location=0) in vec2 out_uv;
layout(location=0) out vec4 out_color;
void main() {
    if(fx.config.z<=0.5) {
        out_color=texture(ui_texture,out_uv);
        return;
    }
    vec4 base=texture(ui_texture,vec2(out_uv.x,out_uv.y*0.5));
    vec4 overlay=texture(ui_texture,vec2(out_uv.x,0.5+out_uv.y*0.5));
    vec4 result=vec4(clamp(overlay.rgb+base.rgb*(1.0-overlay.a),0.0,1.0),
                     clamp(overlay.a+base.a*(1.0-overlay.a),0.0,1.0));
    if(fx.config.w>0.5) {
        // UI art is authored in SDR sRGB; map it to 203-nit Rec.2020 PQ.
        vec3 linear=mix(result.rgb/12.92,
            pow((result.rgb+.055)/1.055,vec3(2.4)),
            step(vec3(.04045),result.rgb));
        vec3 rec2020=mat3(
            .627404,.069097,.0163916,
            .329283,.919540,.0880132,
            .0433136,.011362,.895595
        )*(linear*203.0/10000.0);
        const float m1=2610.0/16384.0,m2=2523.0/32.0;
        const float c1=3424.0/4096.0,c2=2413.0/128.0,c3=2392.0/128.0;
        vec3 p=pow(clamp(rec2020,0.0,1.0),vec3(m1));
        result.rgb=pow((c1+c2*p)/(1.0+c3*p),vec3(m2));
    }
    out_color=result;
}
