#version 450
layout(location=0) in vec3 position;
layout(location=1) in vec4 tint;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 color;
layout(location=1) out vec2 texCoord;

void main()
{
    // MyGUI already clipped, rotated and scaled these triangles in GL clip space.
    gl_Position = vec4(position.x, -position.y, 0.0, 1.0);
    color = tint;
    texCoord = uv;
}
