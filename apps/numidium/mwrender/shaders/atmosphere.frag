#version 450
layout(location=0) in vec3 ray;
layout(location=1) in vec3 uvAlpha;
layout(location=2) flat in int layer;
layout(location=0) out vec4 outColor;
layout(set=1,binding=0) uniform Lighting { vec4 ambient, sun, directionCount, fog, range; } scene;
layout(set=1,binding=1) uniform Environment { vec4 sky, cloud, weather, water, rotation, sun, disc; } env;
layout(set=1,binding=2) uniform sampler2D surfaceMap;
layout(set=1,binding=3) uniform sampler2D nextClouds;

vec3 encode(vec3 rgb)
{
    if (scene.range.z < .5) return rgb;
    return mix(rgb/12.92,pow((max(rgb,vec3(0))+.055)/1.055,vec3(2.4)),greaterThan(rgb,vec3(.04045)));
}

void main()
{
    if (layer == 0 && env.water.z > .5)
    {
        outColor = vec4(encode(scene.fog.rgb),1);
        return;
    }
    if (layer >= 2)
    {
        vec4 cloud = layer == 2 ? texture(surfaceMap,uvAlpha.xy) : texture(nextClouds,uvAlpha.xy);
        float opacity = layer == 2 ? 1-env.weather.y : env.weather.y;
        vec3 color = mix(scene.fog.rgb,clamp(cloud.rgb*env.cloud.rgb,0,1),uvAlpha.z);
        outColor = vec4(encode(color),cloud.a*opacity*uvAlpha.z);
        return;
    }
    vec3 dir = normalize(ray);
    // The atmosphere mesh interpolates the transition from fog at the
    // horizon to the current weather colour. Fill the zenith above it.
    float fade = layer == 1 ? uvAlpha.z : smoothstep(0,.45,dir.z);
    float alignment = max(0,dot(dir,env.sun.xyz/max(.00001,length(env.sun.xyz))));
    float halo = .3*pow(alignment,64)*env.sun.w;
    vec3 sky = mix(scene.fog.rgb,env.sky.rgb,fade) + scene.sun.rgb*halo;
    sky = mix(sky,env.disc.rgb,env.disc.a*smoothstep(.9994,.9997,alignment));
    outColor = vec4(encode(sky),1);
}
