#version 450
// GPU object-ID pass: exact linear UNORM token bytes, no atmosphere,
// exposure, film transform, texture, or scene lighting.
layout(location=0) in vec4 vertex_color;
layout(location=0) out vec4 output_color;
void main() {
    output_color=vec4(vertex_color.rgb,1.0);
}
