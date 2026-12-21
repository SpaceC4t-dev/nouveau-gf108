#version 450
layout(push_constant) uniform PC { uint idx; } pc;
layout(location = 0) in vec4 v_col;
layout(location = 0) out vec4 o_col;
void main() {
   float tbl[20];
   for (int i = 0; i < 20; i++)
      tbl[i] = float(i) * 0.05;
   tbl[(pc.idx + 3u) % 20u] = 0.5;
   float b = tbl[(pc.idx + 3u) % 20u];
   o_col = vec4(v_col.r, v_col.g, b, 1.0);
}
