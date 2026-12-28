#version 450
layout(push_constant) uniform Matrices { mat4 projection; mat4 modelView; } matrices;
layout(location=0) out vec3 ray;
layout(location=1) flat out vec3 camera;
layout(location=2) flat out vec2 depthParams;
layout(location=3) flat out vec3 sunDirection;
layout(binding=0) uniform Lighting { vec4 ambient, sun, directionCount, fog, range; } scene;

void main()
{
    vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2 - 1;
    mat4 proj = matrices.projection;
    mat3 world = transpose(mat3(matrices.modelView));
    camera = -world * matrices.modelView[3].xyz;
    ray = world * vec3((p + proj[2].xy) / vec2(proj[0][0],proj[1][1]),-1);
    depthParams = vec2(proj[3][2],-proj[2][2]);
    sunDirection = world * scene.directionCount.xyz;
    gl_Position = vec4(p,0,1);
}
