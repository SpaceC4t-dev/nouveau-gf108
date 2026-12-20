#version 450
// Arithmetic with immediate operands, the paths NAK promotes to a c[1]
// constant-bank ALU source on SM20 (0031): plain immediate, negate-modified
// immediate, integer immediate, and a compare against an immediate.
layout(location = 0) in vec4 vCol;
layout(location = 0) out vec4 outCol;
void main() {
   float a = vCol.x;
   float b = vCol.y;
   float r = clamp(a * 2.0 + 0.25, 0.0, 1.0);
   float g = clamp(-(1.5 * a) - b + 0.75, 0.0, 1.0);
   float bi = float(uint(vCol.z * 10.0) + 7u) / 255.0;
   float s = (a > 0.5) ? 1.0 : 0.25;
   outCol = vec4(r, g, bi, s);
}
