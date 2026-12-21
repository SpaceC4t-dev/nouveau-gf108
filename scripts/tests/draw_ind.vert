#version 450
layout(location = 0) in vec2 a_pos;
layout(location = 0) flat out uint v_inst;
void main() {
   v_inst = uint(gl_InstanceIndex);
   gl_Position = vec4(a_pos, 0.0, 1.0);
}
