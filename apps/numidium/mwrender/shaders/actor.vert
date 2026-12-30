#version 450
#extension GL_GOOGLE_include_directive : require
#include "vegetation.glsl"
layout(push_constant) uniform Matrices { mat4 projection; mat4 modelView; } matrices;
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec4 color;
layout(location=3) in vec2 uv;
#ifdef PAGED
layout(location=5) in mat4 model;
#else
layout(location=4) in uvec2 influences;
#endif
#ifdef INDEXED
layout(location=4) in uint surfaceIndex;
layout(location=5) flat out uint surfaceID;
struct Surface { vec4 diffuse, ambient, emissive, specular, flags, uvX, uvY; };
layout(std140,set=1,binding=1) uniform Table { Surface surfaces[24]; };
#define material surfaces[surfaceIndex]
#else
layout(set=1,binding=1) uniform Material { vec4 diffuse, ambient, emissive, specular, flags, uvX, uvY; } material;
layout(std430, set=1,binding=5) readonly buffer Palette { mat4 joints[]; };
layout(std430, set=1,binding=6) readonly buffer Weights { vec2 weights[]; };
#endif
layout(location=0) out vec3 eyePosition;
layout(location=1) out vec3 eyeNormal;
layout(location=2) out vec4 tint;
layout(location=3) out vec2 texCoord;
layout(location=4) out vec2 glowCoord;

void main()
{
#ifdef INDEXED
    surfaceID = surfaceIndex;
#endif
    vec4 vertex = vec4(position, 1.0);
    vec3 n = normal;
#ifdef PAGED
    mat4 view = matrices.modelView * model;
#else
    mat4 view = matrices.modelView;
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
    else if (influences.x == 1)
    {
        mat4 instance = joints[gl_InstanceIndex];
        vertex = instance * vertex;
        n = mat3(instance) * normal;
        float bend = clamp(position.z/64.0,0,1);
        float phase = dot(instance[3].xy,vec2(.014,.019)) + scene.range.w*2.0;
        vertex.xy += bend*bend*min(abs(scene.ambient.w),12.0)*vec2(sin(phase),cos(.73*phase));
    }
    else if (influences.x == 2)
    {
        vec4 base = joints[gl_InstanceIndex][0];
        vec3 up = joints[gl_InstanceIndex][1].xyz;
        vec3 camera = (inverse(matrices.modelView) * vec4(0,0,0,1)).xyz;
        vec3 right = normalize(cross(up, camera-base.xyz));
        vertex.xyz = base.xyz + position.z*up + position.x*base.w*right;
        n = normalize(cross(right,up));
    }
#endif
    vertex.xyz = sway(vertex.xyz, position.z, material.flags.w);
    vec4 eye = view * vertex;
    if (material.uvY.z != 0.0)
    {
        vec3 up = material.uvY.z > 1.5 ? normalize(view[2].xyz) : vec3(0,1,0);
        vec3 right = cross(up,vec3(0,0,1));
        right = length(right) < .0001 ? vec3(1,0,0) : normalize(right);
        float scale = length(view[0].xyz);
        eye.xyz = view[3].xyz + scale * (vertex.x * right + vertex.z * up - vertex.y * cross(right,up));
    }
    gl_Position = matrices.projection * eye;
    if (material.flags.z < 0) gl_Position.z = 1e-8 * gl_Position.w;
    eyePosition = eye.xyz;
    // Cofactors preserve the winding of mirrored parts and handle nonuniform actor scale.
    // The fragment shader orients the normal using gl_FrontFacing. UI targets retain
    // the bottom-left texture origin, reversing the winding relative to the main view.
    mat3 m = mat3(view);
    mat3 cofactor = mat3(cross(m[1], m[2]), cross(m[2], m[0]), cross(m[0], m[1]));
    eyeNormal = (cofactor * n) * (matrices.projection[1][1] > 0.0 ? -1.0 : 1.0);
    tint = color;
    texCoord = vec2(dot(material.uvX,vec4(uv,0,1)),dot(material.uvY,vec4(uv,0,1)));
    glowCoord = uv;
    if (material.specular.a < 0.0)
    {
        vec3 reflected = reflect(normalize(eye.xyz), normalize(eyeNormal));
        glowCoord = vec2(.5) + reflected.xy / max(.0001, 2.0 * length(reflected + vec3(0,0,1)));
    }
}
