#version 450
layout(push_constant) uniform Matrices { mat4 projection; mat4 modelView; } matrices;
layout(set=1,binding=1) uniform Environment { vec4 sky, cloud, weather, water, rotation, sun, disc, moons[6], scattering, cycle; } env;
layout(location=0) in vec4 vertex;
layout(location=1) in vec4 attributes;
layout(location=0) out vec3 ray;
layout(location=1) out vec3 uvAlpha;
layout(location=2) flat out int layer;

void main()
{
    layer = int(vertex.w);
    uvAlpha = attributes.xyz;
    ray = vertex.xyz;
    if (layer == 0)
    {
        mat4 p = matrices.projection;
        ray = transpose(mat3(matrices.modelView))*vec3((vertex.xy+p[2].xy)/vec2(p[0][0],p[1][1]),-1);
        gl_Position = vec4(vertex.xy,0,1);
        return;
    }
    if (layer >= 2)
    {
        vec2 axis = layer == 2 ? env.rotation.xy : env.rotation.zw;
        ray.xy = mat2(axis,vec2(-axis.y,axis.x))*ray.xy;
        uvAlpha.y += env.weather.x;
    }
    // Sky stays at infinity even in the mirror's oblique projection.
    gl_Position = matrices.projection*vec4(mat3(matrices.modelView)*ray,1);
    gl_Position.z = 0;
}
