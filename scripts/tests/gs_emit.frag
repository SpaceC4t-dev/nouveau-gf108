#version 450
layout(location = 0) in vec4 g_col;
layout(location = 0) out vec4 o_col;
void main() {
   o_col = g_col;
}
