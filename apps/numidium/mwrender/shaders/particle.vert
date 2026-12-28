#version 450
layout(push_constant) uniform Matrices { mat4 projection; mat4 modelView; } matrices;
layout(binding=0) uniform Lighting { vec4 ambient, sun, directionCount, fog, range; } scene;
struct Particle { vec4 centerSize, tint, tile, rightAxis, upAxis; };
layout(std430,binding=5) readonly buffer Instances { Particle particles[]; };
layout(location=0) out vec2 texCoord;
layout(location=1) out vec4 color;

void main()
{
    const vec2 corners[6] = vec2[](vec2(0,0),vec2(1,0),vec2(1,1),vec2(1,1),vec2(0,1),vec2(0,0));
    Particle p = particles[gl_InstanceIndex];
    vec2 corner = corners[gl_VertexIndex];
    vec4 eye = matrices.modelView*vec4(p.centerSize.xyz,1);
    vec2 local = (corner*2-1)*p.centerSize.w;
    vec3 delta = local.x*p.rightAxis.xyz + local.y*p.upAxis.xyz;
    if (p.rightAxis.w>0)
        eye.xyz += mat3(matrices.modelView)*delta;
    else
        eye.xyz += length(matrices.modelView[0].xyz)*delta;
    gl_Position = matrices.projection*eye;
    texCoord = p.tile.xy + corner*p.tile.zw;
    color = p.tint;
    color.a *= 1-clamp((length(eye.xyz)-scene.range.x)/max(1,scene.range.y-scene.range.x),0,1);
}
