#version 450
layout(points) in;
layout(triangle_strip, max_vertices = 6) out;
layout(location = 0) out vec4 g_col;
void main() {
   /* Left half red triangle */
   g_col = vec4(1.0, 0.0, 0.0, 1.0);
   gl_Position = vec4(-1.0, -1.0, 0.0, 1.0); EmitVertex();
   gl_Position = vec4( 0.0, -1.0, 0.0, 1.0); EmitVertex();
   gl_Position = vec4(-1.0,  1.0, 0.0, 1.0); EmitVertex();
   EndPrimitive();
   /* Right half green triangle */
   g_col = vec4(0.0, 1.0, 0.0, 1.0);
   gl_Position = vec4( 0.0, -1.0, 0.0, 1.0); EmitVertex();
   gl_Position = vec4( 1.0, -1.0, 0.0, 1.0); EmitVertex();
   gl_Position = vec4( 1.0,  1.0, 0.0, 1.0); EmitVertex();
   EndPrimitive();
}
