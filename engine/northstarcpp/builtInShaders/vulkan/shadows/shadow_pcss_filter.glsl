// NorthStar PCSS 1.0 — common source for Vulkan Deferred, World and YMAT.
// This file is included by glslc; dynamic Material Graph embeds its contents.
// Inputs use light-space orthographic 0..1 depth; returns direct visibility.
// Original NorthStar implementation, not copied from external game source.
//
// PCSS stages: blocker search -> average blocker depth -> world-space
// penumbra projection -> variable-radius percentage-closer filtering.
// pcss = {enabled, tan(sun_angular_radius), max_texel_radius, quality[1..3]}.
const vec2 ns_pcss_disk[24]=vec2[24](
    vec2(.10,.04),vec2(-.24,.17),vec2(.05,-.30),vec2(.34,-.13),
    vec2(-.08,.43),vec2(-.44,-.18),vec2(.43,.32),vec2(.17,-.51),
    vec2(-.51,.37),vec2(-.29,-.56),vec2(.65,-.01),vec2(.50,-.43),
    vec2(-.05,.69),vec2(-.70,-.06),vec2(.06,-.75),vec2(.73,.20),
    vec2(-.65,-.46),vec2(-.41,.71),vec2(.48,.67),vec2(.78,-.34),
    vec2(-.82,.27),vec2(.30,-.87),vec2(-.17,-.94),vec2(.87,.49)
);
float ns_shadow_pcf3(sampler2DArray depth_map,ivec2 pixel,
                     ivec2 dimensions,int layer,float receiver) {
    float visible=0.;
    for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x) {
        ivec2 xy=clamp(pixel+ivec2(x,y),ivec2(0),dimensions-1);
        visible+=receiver<=texelFetch(depth_map,ivec3(xy,layer),0).r?1.:0.;
    }
    return visible/9.;
}
float ns_shadow_pcss(sampler2DArray depth_map,vec2 uv,int layer,
                     float receiver,float bias,mat4 world_to_light,
                     vec4 settings,float adaptive_lod) {
    ivec2 dimensions=textureSize(depth_map,0).xy;
    ivec2 pixel=clamp(ivec2(uv*vec2(dimensions)),ivec2(0),dimensions-1);
    float compare_depth=receiver-bias;
    if(settings.x<.5 || (adaptive_lod>.5 && layer>=2))
        return ns_shadow_pcf3(depth_map,pixel,dimensions,layer,compare_depth);

    float quality=max(1.,settings.w-(adaptive_lod>.5?float(layer):0.));
    int blocker_taps=quality<1.5?8:(quality<2.5?12:16);
    int filter_taps=quality<1.5?12:(quality<2.5?16:24);
    float blocker_sum=0.;
    int blockers=0;
    // Bounded search region: a receiver with no blockers is fully lit.
    float search_radius=min(settings.z,6.);
    for(int i=0;i<16;++i) {
        if(i>=blocker_taps)break;
        ivec2 xy=clamp(pixel+ivec2(round(ns_pcss_disk[i]*search_radius)),
                       ivec2(0),dimensions-1);
        float d=texelFetch(depth_map,ivec3(xy,layer),0).r;
        if(d<compare_depth) {
            blocker_sum+=d;
            ++blockers;
        }
    }
    if(blockers==0)return 1.;
    float avg_blocker=blocker_sum/float(blockers);
    // CSM matrices are orthographic. Convert shadow [0,1] depth
    // separation into world metres, then into shadow-map texels.
    float depth_per_metre=max(1.e-7,length(vec3(
        world_to_light[0][2],world_to_light[1][2],world_to_light[2][2])));
    float texels_per_metre=.5*float(dimensions.x)*length(vec3(
        world_to_light[0][0],world_to_light[1][0],world_to_light[2][0]));
    float separation_m=max(0.,compare_depth-avg_blocker)/depth_per_metre;
    float penumbra=clamp(separation_m*settings.y*texels_per_metre,
                         .65,settings.z);
    // Stabilize near-contact shadows and avoid 24 taps where fixed PCF
    // gives a better hard-contact result at less cost.
    if(penumbra<=1.05)
        return ns_shadow_pcf3(depth_map,pixel,dimensions,layer,compare_depth);
    float visibility=0.;
    for(int i=0;i<24;++i) {
        if(i>=filter_taps)break;
        ivec2 xy=clamp(pixel+ivec2(round(ns_pcss_disk[i]*penumbra)),
                       ivec2(0),dimensions-1);
        float depth=texelFetch(depth_map,ivec3(xy,layer),0).r;
        visibility+=compare_depth<=depth?1.:0.;
    }
    return visibility/float(filter_taps);
}
