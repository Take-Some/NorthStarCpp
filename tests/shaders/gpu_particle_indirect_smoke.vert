#version 450
// Same source particle produced by compute via set=0 binding=4.
struct Particle {vec4 position_age,velocity_life,visual;uvec4 metadata;};
layout(set=0,binding=4,std430) readonly buffer DrawSource {Particle data[];} particles;
layout(location=0) out vec4 tint;
void main(){
 const vec2 q[6]=vec2[6](
   vec2(-1,-1),vec2(1,-1),vec2(-1,1),
   vec2(-1,1),vec2(1,-1),vec2(1,1));
 Particle p=particles.data[gl_InstanceIndex];
 vec2 xy=p.position_age.xz;
 xy=vec2(p.position_age.x*.15,(p.position_age.y-2.)*.15);
 gl_Position=vec4(xy+q[gl_VertexIndex%6]*.11,.5,1.);
 tint=vec4(1.,.2,.12,1.);
}
