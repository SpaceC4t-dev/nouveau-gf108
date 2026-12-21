#version 450
layout(location = 0) flat in uint v_inst;
layout(location = 0) out vec4 o_col;
void main() {
   o_col = vec4(float(v_inst) * 0.2, 0.5, float(gl_PrimitiveID & 1) * 0.5, 1.0);
}
