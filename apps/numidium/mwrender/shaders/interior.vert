#version 450
layout(push_constant) uniform Matrices { mat4 projection; mat4 modelView; } matrices;
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec4 color;
layout(location=3) in vec2 uv;
layout(location=4) in vec2 glowUV;
#ifdef INDIRECT
layout(location=5) in mat4 model;
#endif
layout(location=0) out vec3 eyePosition;
layout(location=1) out vec3 eyeNormal;
layout(location=2) out vec4 tint;
layout(location=3) out vec2 texCoord;
layout(location=4) out vec2 glowCoord;

void main()
{
    mat4 view = matrices.modelView;
#ifdef INDIRECT
    view *= model;
#endif
    vec4 eye = view * vec4(position, 1.0);
    gl_Position = matrices.projection * eye;
    eyePosition = eye.xyz;
    eyeNormal = mat3(view) * normal;
    tint = color;
    texCoord = uv;
    glowCoord = glowUV;
}
