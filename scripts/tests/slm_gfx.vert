#version 450
layout(push_constant) uniform PC { uint idx; } pc;
layout(location = 0) out vec4 v_col;
void main() {
   vec2 pos[4] = vec2[](
      vec2(-1.0, -1.0), vec2(1.0, -1.0),
      vec2(-1.0,  1.0), vec2(1.0,  1.0)
   );
   float lut[16];
   for (int i = 0; i < 16; i++)
      lut[i] = float(i) / 16.0;
   lut[pc.idx & 15u] = 0.75;
   float r = lut[pc.idx & 15u];
   float g = lut[(pc.idx + 4u) & 15u];
   v_col = vec4(r, g, 0.25, 1.0);
   gl_Position = vec4(pos[gl_VertexIndex], 0.0, 1.0);
}
