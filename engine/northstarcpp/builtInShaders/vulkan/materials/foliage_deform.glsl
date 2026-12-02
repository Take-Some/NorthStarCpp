// Shared by rigid color/depth passes. Also executed by the CPU numeric test
// through its small vector adapter and bounded trail accessor. The accessor
// keeps uniform reads inside the contact branch instead of copying an array.
#ifndef NS_FOLIAGE_DEFORM_GLSL
#define NS_FOLIAGE_DEFORM_GLSL

struct NsFoliageResult { vec3 position; vec3 normal; };

bool ns_foliage_finite(float v) { return !isnan(v) && !isinf(v); }
bool ns_foliage_finite3(vec3 v) {
    return ns_foliage_finite(v.x) && ns_foliage_finite(v.y) && ns_foliage_finite(v.z);
}
vec3 ns_foliage_unit(vec3 v,vec3 fallback) {
    float squared=dot(v,v);
    return ns_foliage_finite(squared) && squared>1.e-12?v/sqrt(squared):fallback;
}
vec3 ns_foliage_side(vec3 up) {
    vec3 axis=abs(up.y)<.8?vec3(0.,1.,0.):vec3(1.,0.,0.);
    return ns_foliage_unit(cross(up,axis),vec3(1.,0.,0.));
}

NsFoliageResult ns_foliage_deform(vec3 local_position,vec3 world_position,
    vec3 world_normal,vec3 instance_origin,vec4 bend_anchor,
    vec4 gradient_height,vec4 response,vec4 frame) {
    NsFoliageResult result;
    result.position=world_position;
    result.normal=ns_foliage_unit(world_normal,vec3(0.,1.,0.));
    vec3 gradient=vec3(gradient_height.x,gradient_height.y,gradient_height.z);
    vec3 bend=vec3(bend_anchor.x,bend_anchor.y,bend_anchor.z);
    float inverse_world_height=length(gradient);
    if(!ns_foliage_finite3(gradient) || !ns_foliage_finite3(bend) ||
       !ns_foliage_finite(bend_anchor.w) || !ns_foliage_finite(gradient_height.w) ||
       !ns_foliage_finite3(vec3(response.x,response.y,response.z)) ||
       !ns_foliage_finite(response.w) || !ns_foliage_finite(inverse_world_height) ||
       gradient_height.w<=0. || inverse_world_height<=1.e-8)return result;
    float h=clamp((local_position.y-bend_anchor.w)*gradient_height.w,0.,1.);
    if(h<=0.)return result; // Roots never move, including under direct contact.
    float world_height=1./inverse_world_height;
    vec3 up=gradient/inverse_world_height;
    float weight=h*h*(3.-2.*h),weight_derivative=6.*h*(1.-h);
    float time=ns_foliage_finite(frame.x)?frame.x:0.;

    // The CPU supplies the actual spatial wind and authored response. Only
    // bounded stem/tip variation is added; zero wind stays exactly still.
    float wind_limit=min(max(response.x,0.),world_height*.65);
    float magnitude=length(bend);
    if(!ns_foliage_finite(magnitude))return result;
    if(magnitude>wind_limit && magnitude>0.)bend*=wind_limit/magnitude;
    magnitude=min(magnitude,wind_limit);
    float flexibility=1.-clamp(response.z,0.,1.);
    float phase=instance_origin.x*.27+instance_origin.z*.19;
    float stem=.76+.09*sin(time*.73+phase);
    float tip=.15*flexibility*sin(time*3.1+phase*1.87+
        local_position.x*2.7+local_position.z*1.9);
    vec3 side=ns_foliage_unit(cross(up,bend),ns_foliage_side(up));
    vec3 flutter=side*(magnitude*tip);
    float tip_weight=h*h*h*h;
    vec3 displacement=bend*(stem*weight)+flutter*tip_weight;
    vec3 derivative=bend*(stem*weight_derivative)+flutter*(4.*h*h*h);

    // Capsules between consecutive samples avoid dotted footprints. Each
    // contribution has a compact radius and smooth finite recovery time.
    if(response.y>.5 && ns_foliage_finite(frame.y) && ns_foliage_finite(frame.z) &&
       ns_foliage_finite(frame.w) && frame.y>0. && frame.z>0.) {
        int count=int(clamp(frame.w+.5,0.,16.));
        int segments=max(count-1,1);
        vec3 root=world_position-up*(h*world_height);
        vec3 sum=vec3(0.),strongest=ns_foliage_side(up);
        float maximum=0.;
        for(int i=0;i<16;++i) {
            if(i>=segments || count==0)break;
            vec4 a=NS_FOLIAGE_TRAIL(i),b=NS_FOLIAGE_TRAIL(min(i+1,count-1));
            if(!ns_foliage_finite3(vec3(a.x,a.y,a.z)) || !ns_foliage_finite(a.w) ||
               !ns_foliage_finite3(vec3(b.x,b.y,b.z)) || !ns_foliage_finite(b.w) ||
               a.w<0. || b.w<0.)continue;
            vec3 along=vec3(b.x-a.x,0.,b.z-a.z);
            float squared=dot(along,along);
            float t=squared>1.e-8?clamp(dot(vec3(root.x-a.x,0.,root.z-a.z),along)/squared,0.,1.):0.;
            float age=mix(a.w,b.w,t);
            if(age>=frame.z)continue;
            vec3 center=vec3(mix(a.x,b.x,t),mix(a.y,b.y,t),mix(a.z,b.z,t));
            vec3 away=vec3(root.x-center.x,0.,root.z-center.z);
            float distance=length(away);
            float influence=(1.-smoothstep(frame.y*.2,frame.y,distance))*
                (1.-smoothstep(.12,.75+frame.y*.25,abs(root.y-center.y)))*
                (1.-smoothstep(0.,frame.z,age));
            if(!(influence>0.))continue;
            vec3 direction=distance>1.e-5?away/distance:ns_foliage_unit(along,ns_foliage_side(up));
            direction=ns_foliage_unit(direction-up*dot(up,direction),ns_foliage_side(up));
            sum+=direction*(influence*influence);
            if(influence>maximum){maximum=influence;strongest=direction;}
        }
        vec3 direction=ns_foliage_unit(sum,strongest);
        float contact_limit=min(.35,world_height*clamp(response.w,0.,.75));
        vec3 contact=direction*(contact_limit*maximum);
        displacement+=contact*weight;
        derivative+=contact*weight_derivative;
    }
    if(!ns_foliage_finite3(displacement) || !ns_foliage_finite3(derivative))return result;
    result.position+=displacement;
    // Inverse transpose of the height-weighted shear, including vertical
    // updrafts. The field is sampled at the root, never at the bent tip.
    float denominator=1.+dot(gradient,derivative);
    if(abs(denominator)<.2)denominator=denominator<0.?-.2:.2;
    result.normal=ns_foliage_unit(result.normal-
        gradient*(dot(derivative,result.normal)/denominator),result.normal);
    return result;
}
#endif
