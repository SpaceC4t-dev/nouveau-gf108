#version 450
layout(set = 0, binding = 0) uniform sampler2D tex;
layout(location = 0) out vec4 outCol;
void main() { outCol = texture(tex, vec2(0.5, 0.5)); }
