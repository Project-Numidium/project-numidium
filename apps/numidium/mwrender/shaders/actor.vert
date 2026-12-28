#version 450
layout(push_constant) uniform Matrices { mat4 projection; mat4 modelView; } matrices;
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec4 color;
layout(location=3) in vec2 uv;
layout(location=4) in uvec2 influences;
layout(std430, binding=5) readonly buffer Palette { mat4 joints[]; };
layout(std430, binding=6) readonly buffer Weights { vec2 weights[]; };
layout(location=0) out vec3 eyePosition;
layout(location=1) out vec3 eyeNormal;
layout(location=2) out vec4 tint;
layout(location=3) out vec2 texCoord;
layout(location=4) out vec2 glowCoord;

void main()
{
    vec4 vertex = vec4(position, 1.0);
    vec3 n = normal;
    if (influences.y != 0)
    {
        mat4 skin = mat4(0.0);
        for (uint i = 0; i < influences.y; ++i)
        {
            vec2 weight = weights[influences.x + i];
            skin += joints[uint(weight.x)] * weight.y;
        }
        vertex.xyz = (skin * vertex).xyz;
        n = mat3(skin) * normal;
    }
    vec4 eye = matrices.modelView * vertex;
    gl_Position = matrices.projection * eye;
    eyePosition = eye.xyz;
    // Cofactors preserve the winding of mirrored parts and handle nonuniform actor scale.
    // The fragment shader orients the normal using gl_FrontFacing. UI targets retain
    // the bottom-left texture origin, reversing the winding relative to the main view.
    mat3 m = mat3(matrices.modelView);
    mat3 cofactor = mat3(cross(m[1], m[2]), cross(m[2], m[0]), cross(m[0], m[1]));
    eyeNormal = (cofactor * n) * (matrices.projection[1][1] > 0.0 ? -1.0 : 1.0);
    tint = color;
    texCoord = uv;
    glowCoord = uv;
}
