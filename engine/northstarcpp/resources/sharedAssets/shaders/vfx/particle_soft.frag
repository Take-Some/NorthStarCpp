#version 450
// Vulkan soft particle: matches particle_soft.hlsl linear depth feather.
layout(set=0,binding=0,std140) uniform View {
 mat4 view_projection;
 vec4 camera_right,camera_up,clip_params,viewport;
} frame;
layout(set=0,binding=2) uniform sampler2D atlas;
layout(set=0,binding=3) uniform sampler2D scene_depth;
layout(location=0) in vec2 texcoord;
layout(location=1) in vec4 tint;
layout(location=2) in float opacity;
layout(location=0) out vec4 out_color;
float linear_depth(float z) {
 float n=max(.001,frame.clip_params.x);
 float f=max(n+.1,frame.clip_params.y);
 if(frame.clip_params.w>.5)z=1.-z;
 return n*f/max(.00001,f-z*(f-n));
}
void main() {
 vec4 sprite=texture(atlas,texcoord);
 vec2 uv=gl_FragCoord.xy/frame.viewport.xy;
 float depth=texture(scene_depth,uv).r;
 float fade=depth>=1. && frame.clip_params.w<.5?1.:
   clamp((linear_depth(depth)-linear_depth(gl_FragCoord.z))/
          max(.01,frame.clip_params.z),0.,1.);
 out_color=vec4(sprite.rgb*tint.rgb,
                clamp(sprite.a*opacity*fade,0.,1.));
}
