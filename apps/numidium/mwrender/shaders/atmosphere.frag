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
    if (env.water.w < .5)
    {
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
        return;
    }

    // Intersect the eye ray with the actual water level. Use the same reverse-Z projection as the land.
    if (abs(ray.z) < 1e-6) discard;
    float t = (env.water.x-camera.z)/ray.z;
    float depth = depthParams.x/t + depthParams.y;
    if (t <= 0 || depth <= 0 || depth > 1) discard;
    gl_FragDepth = depth;
    // Match the world-space bands of the compatibility water material.
    vec2 uv = (camera.xy + ray.xy*t) * (3.0*75.0/(8192.0*5.0));
    const float scales[6] = float[](.05,.1,.25,.5,1,2);
    const float speeds[6] = float[](.04,.08,.07,.09,.4,.7);
    const vec2 drift[6] = vec2[](vec2(-.015,-.005),vec2(.02,.015),vec2(-.04,-.03),
        vec2(.03,.04),vec2(-.02,.1),vec2(.1,-.06));
    vec3 previous = vec3(0,0,1), sum = vec3(0);
    float rain = clamp(env.weather.w,0,1);
    for (int i=0; i<6; ++i)
    {
        vec2 coord = uv*scales[i] + (vec2(.1,-.16)*speeds[i]+drift[i])*env.water.y
            - .05*previous.xy/max(.05,previous.z);
        previous = texture(surfaceMap,coord).rgb*2-1;
        sum += previous*(1+rain*float(i/2));
    }
    vec3 n = normalize(vec3(-sum.xy*mix(.5,2.5,rain),sum.z));
    float fresnel = .15+.85*pow(1-clamp(abs(dot(dir,n)),0,1),4);
    float glint = pow(max(dot(reflect(dir,n),sunDirection),0),96);
    vec3 reflected = mix(scene.fog.rgb,env.sky.rgb,clamp(reflect(dir,n).z*2,0,1));
    vec3 rgb = mix(scene.ambient.rgb*vec3(.19,.39,.45),reflected,fresnel)+glint*scene.sun.rgb;
    if (env.water.z > .5) rgb = mix(rgb,scene.fog.rgb,.65);
    float fog = clamp((length(ray)*t-scene.range.x)/max(1,scene.range.y-scene.range.x),0,1);
    outColor = vec4(encode(mix(rgb,scene.fog.rgb,fog)),mix(.55,1,max(fresnel,fog)));
}
