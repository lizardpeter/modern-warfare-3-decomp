#version 460
// Test shader: writes what capture.geom passes it.
layout(location = 0) flat in vec4 value;
layout(location = 0) out vec4 color;

void main()
{
	color = value;
}
