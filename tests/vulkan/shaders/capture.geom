#version 460
// Test shader: turns everything a vertex shader wrote for one vertex into pixels, so a test can read it back: one
// column per vertex, the rows the position, the 14 varyings (GfxVkSm3_VaryingLocation) and the point size.
layout(points) in;
layout(points, max_vertices = 16) out;
layout(location = 0) in vec4 varyings[][14];
layout(location = 0) flat out vec4 value;

void main()
{
	for (int row = 0; row < 16; row++)
	{
		gl_Position = vec4((gl_PrimitiveIDIn + 0.5) / 4.0 * 2.0 - 1.0, 1.0 - (row + 0.5) / 16.0 * 2.0, 0.5, 1.0);
		gl_PointSize = 1.0;
#ifdef POINT_SIZE
		const vec4 size = vec4(gl_in[0].gl_PointSize);
#else
		const vec4 size = vec4(0.0);
#endif
		value = row == 0 ? gl_in[0].gl_Position : row == 15 ? size : varyings[0][row - 1];
		EmitVertex();
		EndPrimitive();
	}
}
