#version 450
layout(location=0) in vec3 ray;
layout(location=1) flat in vec3 camera;
layout(location=2) flat in vec2 depthParams;
layout(location=3) flat in vec3 sunDirection;
layout(location=0) out vec4 outColor;
layout(binding=0) uniform Lighting { vec4 ambient, sun, directionCount, fog, range; } scene;
layout(binding=1) uniform Environment { vec4 sky, cloud, weather, water, rotation; } env;
layout(binding=2) uniform sampler2D surfaceMap;
layout(binding=3) uniform sampler2D nextClouds;

vec3 encode(vec3 rgb)
{
    if (scene.range.z < .5) return rgb;
    return mix(rgb/12.92,pow((max(rgb,vec3(0))+.055)/1.055,vec3(2.4)),greaterThan(rgb,vec3(.04045)));
}

vec2 cloudUV(vec3 dir, vec2 axis)
{
    vec2 rotated = vec2(dot(dir.xy,axis), dot(dir.xy,vec2(-axis.y,axis.x)));
    return .5 + rotated / (1.5 + dir.z) + vec2(0,env.weather.x);
}

void main()
{
    vec3 dir = normalize(ray);
    gl_FragDepth = 0;
    vec4 c = mix(texture(surfaceMap,cloudUV(dir,env.rotation.xy)),
        texture(nextClouds,cloudUV(dir,env.rotation.zw)),env.weather.y);
    float cover = c.a * smoothstep(.01,.25,dir.z);
    if (env.sky.a > 0)
    {
        outColor = vec4(encode(c.rgb * env.cloud.rgb),cover);
        return;
    }
    vec3 sky = mix(scene.fog.rgb,env.sky.rgb,smoothstep(0,.45,dir.z));
    float sun = max(0,dot(dir,sunDirection));
    sky += scene.sun.rgb * (.3*pow(sun,64) + smoothstep(.9994,.9997,sun));
    outColor = vec4(encode(mix(sky,c.rgb * env.cloud.rgb,cover)),1);
}
