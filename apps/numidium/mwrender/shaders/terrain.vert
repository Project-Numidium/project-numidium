#version 450
layout(push_constant) uniform Matrices { mat4 projection; mat4 modelView; } matrices;
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec4 color;
layout(location=3) in vec2 uv;
layout(location=0) out vec3 eye;
layout(location=1) out vec3 n;
layout(location=2) out vec3 tint;
layout(location=3) out vec2 st;

void main()
{
    vec4 p = matrices.modelView * vec4(position,1);
    gl_Position = matrices.projection * p;
    eye = p.xyz;
    n = mat3(matrices.modelView) * normal;
    tint = color.rgb;
    st = uv;
}
