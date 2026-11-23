#version 450
// NorthStar GPU particle V2: Vulkan vertex fetch from compacted SSBO.
layout(set=0,binding=0,std140) uniform View {
 mat4 view_projection;
 vec4 camera_right,camera_up,clip_params,viewport;
} frame;
struct Particle {vec4 position_age,velocity_life,visual;uvec4 metadata;};
layout(set=0,binding=1,std430) readonly buffer Particles {Particle data[];} items;
layout(location=0) out vec2 texcoord;
layout(location=1) out vec4 tint;
layout(location=2) out float opacity;
void main(){
 Particle p=items.data[gl_InstanceIndex];
 const vec2 corners[6]=vec2[6](vec2(-1.,1.),vec2(-1.,-1.),vec2(1.,1.),
   vec2(1.,1.),vec2(-1.,-1.),vec2(1.,-1.));
 vec2 q=corners[gl_VertexIndex%6];
 float f=clamp(p.position_age.w/max(.001,p.velocity_life.w),0.,1.);
 float size=max(.001,p.visual.x);
 float scale=p.metadata.x==2u?mix(.7,2.7,f):
             p.metadata.x==6u?mix(1.,.6,f):1.;
 vec3 position=p.position_age.xyz+frame.camera_right.xyz*q.x*size*.5*scale+
               frame.camera_up.xyz*q.y*size*.5*scale;
 gl_Position=frame.view_projection*vec4(position,1.);
 texcoord=vec2(q.x*.5+.5,.5-q.y*.5);
 opacity=clamp(1.-f,0.,1.)*min(1.,f*20.+.15);
 tint=p.metadata.x==6u?vec4(1.,.57,.23,1.):
      p.metadata.x==1u?vec4(1.,.78,.42,1.):
      p.metadata.x==7u?vec4(.55,.75,1.,1.):
      vec4(.71,.75,.79,1.);
}
