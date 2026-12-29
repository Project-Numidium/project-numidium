#version 450
layout(push_constant) uniform Matrices { layout(offset=16) mat4 viewProjection; } camera;
layout(location=0) in vec3 position;

layout(location=1) in vec4 color;
layout(location=0) out vec4 tint;

void main()
{
    tint = color;
    gl_Position = camera.viewProjection * vec4(position, 1);
    gl_Position.z += 0.00001 * gl_Position.w;
}
