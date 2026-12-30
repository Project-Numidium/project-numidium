#version 450
#extension GL_GOOGLE_include_directive : require
#include "scattering.glsl"
layout(set=0,binding=3) uniform sampler2D cloudSky;
layout(location=0) in vec3 ray;
layout(location=1) in vec3 uvAlpha;
layout(location=2) flat in int layer;
layout(location=0) out vec4 outColor;
layout(set=1,binding=0) uniform Lighting { vec4 ambient, sun, directionCount, fog, range; } scene;
layout(set=1,binding=1) uniform Environment { vec4 sky, cloud, weather, water, rotation, sun, disc, moons[6], scattering, cycle; } env;
layout(set=1,binding=2) uniform sampler2D surfaceMap;
layout(set=1,binding=3) uniform sampler2D nextClouds;

layout(set=1,binding=4) uniform sampler2D masser;
layout(set=1,binding=5) uniform sampler2D masserMask;
layout(set=1,binding=6) uniform sampler2D secunda;
layout(set=1,binding=7) uniform sampler2D secundaMask;

vec3 drawMoon(vec3 sky, vec3 dir, int offset, sampler2D phase, sampler2D circle)
{
    vec4 axis = env.moons[offset], right = env.moons[offset+1], tint = env.moons[offset+2];
    float forward = dot(dir,axis.xyz);
    if (forward <= 0 || tint.a <= 0 || axis.w <= 0) return sky;
    vec3 up = cross(right.xyz,axis.xyz);
    vec2 uv = vec2(dot(dir,right.xyz),dot(dir,up))/(forward*axis.w)+.5;
    if (any(greaterThan(abs(uv-.5),vec2(.5)))) return sky;
    vec4 lit = textureLod(phase,uv,0);
    float mask = textureLod(circle,uv,0).a;
    return mix(sky, mix(env.sky.rgb,lit.rgb*tint.rgb,lit.a*right.w), mask*tint.a);
}

vec3 encode(vec3 rgb)
{
    if (scene.fog.w == 0 && scene.range.z < .5) return rgb;
    return mix(rgb/12.92,pow((max(rgb,vec3(0))+.055)/1.055,vec3(2.4)),greaterThan(rgb,vec3(.04045)));
}

void main()
{
    if (layer == 0 && env.water.z > .5)
    {
        outColor = vec4(encode(scene.fog.rgb),1);
        return;
    }
    vec3 dir = normalize(ray);
    float alignment = max(0,dot(dir,env.sun.xyz/max(.00001,length(env.sun.xyz))));
    vec3 sun = directColor(encode(scene.sun.rgb),env.cycle);
    vec3 scattered = sun*(env.cloud.w*sunPhase(alignment));
    if (layer >= 2)
    {
        if (env.weather.w > 0) discard;
        vec4 cloud = layer == 2 ? texture(surfaceMap,uvAlpha.xy) : texture(nextClouds,uvAlpha.xy);
        float opacity = layer == 2 ? 1-env.weather.y : env.weather.y;
        vec3 color = mix(scene.fog.rgb,clamp(cloud.rgb*env.cloud.rgb,0,1),uvAlpha.z);
        // Thin cloud edges transmit more sunlight than dense centers.
        vec3 lit = airLight(encode(color),sun,alignment,dir.z,env.cloud.w,env.scattering.x);
        lit = horizonColor(lit,alignment,dir.z,env.cycle);
        float rim = env.scattering.x*cloud.a*(1-cloud.a)*3;
        float silver = env.scattering.w*cloud.a*(1-cloud.a)*4;
        outColor = vec4(lit*(1-.18*env.scattering.w*cloud.a)+scattered*(1-cloud.a+rim+silver),
            cloud.a*opacity*uvAlpha.z);
        return;
    }
    // The atmosphere mesh interpolates the transition from fog at the
    // horizon to the current weather colour. Fill the zenith above it.
    float fade = layer == 1 ? uvAlpha.z : smoothstep(0,.45,dir.z);
    float halo = .3*pow(alignment,64)*env.sun.w;
    vec3 sky = mix(scene.fog.rgb,env.sky.rgb,fade) + scene.sun.rgb*halo;
    sky = mix(sky,env.disc.rgb,env.disc.a*smoothstep(.9994,.9997,alignment));
    sky = drawMoon(sky,dir,0,masser,masserMask);
    sky = drawMoon(sky,dir,3,secunda,secundaMask);
    vec3 lit = airLight(encode(sky),sun,alignment,dir.z,env.cloud.w,env.scattering.x);
    float daylight = env.disc.a*smoothstep(0,.08,env.sun.z/max(.00001,length(env.sun.xyz)));
    vec3 radiance = scatterAir(lit+scattered,sun,alignment,dir.z,daylight,env.scattering.z);
    radiance = horizonColor(radiance,alignment,dir.z,env.cycle);
    // Sunlit aerosols remain bright above the ridge even at grazing angles.
    float aureole = exp(-32*(1-alignment))*exp(-3*abs(dir.z));
    radiance += vec3(2.2,.74,.08)*aureole*daylight*env.cycle.x;
    // Preserve the white core but let the surrounding sky retain chroma
    // through the filmic shoulder.
    float rim = 1-smoothstep(.9985,.9997,alignment);
    radiance *= mix(vec3(1),vec3(.88,.61,.44),env.cycle.x*rim);
    radiance += encode(env.disc.rgb)*env.scattering.y*daylight*9*smoothstep(.9994,.9997,alignment);
    if (env.weather.w > 0 && dir.z > 0)
    {
        vec4 clouds = textureLod(cloudSky,cloudUV(dir),0);
        radiance = radiance*(1-clouds.a)+clouds.rgb;
    }
    outColor = vec4(radiance,1);
}
