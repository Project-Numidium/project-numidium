#version 450
layout(location=0) in vec2 uv;
layout(location=0) out vec4 outColor;
layout(binding=0) uniform Frame
{
    mat4 inverseView, shadowMatrix;
    vec4 projection, offset, enabled, adjust, bloom, filterParams;
} fx;
layout(binding=1) uniform Lighting { vec4 ambient, sun, directionCount, fog, range; } scene;
layout(binding=2) uniform Environment
{
    vec4 sky, cloud, weather, water, rotation, rippleCount, ripples[32];
} env;
layout(binding=3) uniform sampler2D worldColor;
layout(binding=4) uniform sampler2D worldDepth;
layout(binding=5) uniform sampler2D mirrorColor;
layout(binding=6) uniform sampler2D mirrorDepth;
layout(binding=7) uniform sampler2D shadowDepth;
layout(binding=8) uniform sampler2D surfaceMap;

vec3 encode(vec3 rgb)
{
    if (scene.range.z < .5) return rgb;
    return mix(rgb/12.92,pow((max(rgb,vec3(0))+.055)/1.055,vec3(2.4)),greaterThan(rgb,vec3(.04045)));
}

float distanceAt(float depth)
{
    return fx.projection.z / max(1e-8,depth-fx.projection.w);
}

vec3 shadow(vec3 position, float distanceToEye)
{
    vec3 p = (fx.shadowMatrix * vec4(position,1)).xyz;
    vec2 texel = 1.0/textureSize(shadowDepth,0);
    float bias = min(.005, .6*fwidth(p.z)) + .65*texel.x;
    if (max(abs(p.x),abs(p.y))>1 || p.z<=0 || p.z>=1) return vec3(1);
    float shade = 0;
    for (int i=-1; i<=1; ++i)
        for (int j=-1; j<=1; ++j)
            shade += float(p.z+bias < texture(shadowDepth,p.xy*.5+.5+texel*vec2(i,j)).r);
    float fade = smoothstep(min(fx.offset.w,.999),1,distanceToEye/fx.offset.z);
    vec3 direct = max(scene.sun.rgb,vec3(0));
    return 1 - shade/9 * (1-fade) * direct / max(direct+scene.ambient.rgb,vec3(.01));
}

vec3 water(vec3 camera, vec3 ray, float t, float depth, vec3 below)
{
    vec3 dir = normalize(ray);
    vec3 sunDirection = mat3(fx.inverseView)*scene.directionCount.xyz;
    vec2 pos = camera.xy + ray.xy*t;
    // Match the world-space bands of the compatibility water material.
    vec2 waveUV = pos * (3.0*75.0/(8192.0*5.0));
    const float scales[6] = float[](.05,.1,.25,.5,1,2);
    const float speeds[6] = float[](.04,.08,.07,.09,.4,.7);
    const vec2 drift[6] = vec2[](vec2(-.015,-.005),vec2(.02,.015),vec2(-.04,-.03),
        vec2(.03,.04),vec2(-.02,.1),vec2(.1,-.06));
    vec3 previous = vec3(0,0,1), sum = vec3(0);
    float rain = clamp(env.weather.w,0,1);
    for (int i=0; i<6; ++i)
    {
        vec2 coord = waveUV*scales[i] + (vec2(.1,-.16)*speeds[i]+drift[i])*env.water.y
            - .05*previous.xy/max(.05,previous.z);
        previous = texture(surfaceMap,coord).rgb*2-1;
        sum += previous*(1+rain*float(i/2));
    }
    vec3 n = normalize(vec3(-sum.xy*mix(.5,2.5,rain),sum.z));
    for (int i=0; i<int(env.rippleCount.x); ++i)
    {
        vec3 impulse = env.ripples[i].xyz;
        vec2 radial = pos-impulse.xy;
        float r = length(radial);
        float front = r-impulse.z*85;
        float amplitude = (1-smoothstep(0,2,impulse.z))*exp(-front*front*.002);
        n.xy += .17*amplitude*cos(front*.45)*radial/max(1,r);
    }
    n = normalize(n);
    float fresnel = .15+.85*pow(1-clamp(abs(dot(dir,n)),0,1),4);
    float glint = pow(max(dot(reflect(dir,n),sunDirection),0),96);
    vec3 reflected = encode(mix(scene.fog.rgb,env.sky.rgb,clamp(reflect(dir,n).z*2,0,1)));
    vec2 distortion = n.xy*.08;
    if (fx.enabled.y>0)
    {
        vec2 coord = vec2(1-uv.x,uv.y)+distortion;
        if (texture(mirrorDepth,coord).r>0)
            reflected = texture(mirrorColor,coord).rgb;
    }
    vec3 deep = encode(scene.ambient.rgb*vec3(.19,.39,.45));
    float fog = clamp((length(ray)*t-scene.range.x)/max(1,scene.range.y-scene.range.x),0,1);
    if (fx.enabled.z>0)
    {
        vec2 coord = uv+distortion*.5;
        float sampleDepth = texture(worldDepth,coord).r;
        if (sampleDepth<depth)
            below = texture(worldColor,coord).rgb;
        else
            sampleDepth = texture(worldDepth,uv).r;
        float thickness = max(distanceAt(sampleDepth)-t,0)*length(ray);
        deep = mix(deep,below,exp(-thickness*vec3(.008,.004,.003)));
    }
    vec3 rgb = mix(deep,reflected,fresnel)+glint*encode(scene.sun.rgb);
    if (env.water.z > .5) rgb = mix(rgb,encode(scene.fog.rgb),.65);
    rgb = mix(rgb,encode(scene.fog.rgb),fog);
    return fx.enabled.z>0 ? rgb : mix(below,rgb,mix(.55,1,max(fresnel,fog)));
}

vec3 adjustments(vec3 rgb)
{
    return pow(max(vec3(0),(rgb-.5)*fx.adjust.y+.5),vec3(1/fx.adjust.x));
}

vec3 post(vec3 rgb, float depth)
{
    if (fx.adjust.z>0) return vec3(clamp(distanceAt(depth)*fx.adjust.z/max(1,scene.range.y),0,1));
    if (fx.adjust.w>0) rgb = adjustments(rgb);
    if (fx.bloom.x>0)
    {
        vec2 stepUV = (1+8*fx.bloom.z)/textureSize(worldColor,0);
        float gamma = max(.01,fx.bloom.w);
        vec3 glow = vec3(0);
        for (int i=-2; i<=2; ++i)
            for (int j=-2; j<=2; ++j)
            {
                vec2 p = uv+stepUV*vec2(i,j);
                vec3 sampleColor = texture(worldColor,p).rgb;
                if (fx.adjust.w>0) sampleColor = adjustments(sampleColor);
                float sky = texture(worldDepth,p).r==0 ? fx.filterParams.y : 1;
                glow += sky*float((3-abs(i))*(3-abs(j)))*max(vec3(0),
                    pow(min(sampleColor,vec3(fx.filterParams.x)),vec3(gamma))-fx.bloom.y);
            }
        rgb = pow(pow(rgb,vec3(gamma))+glow*fx.bloom.x/81,vec3(1/gamma));
    }
    if (fx.adjust.w==0 && any(notEqual(fx.adjust.xy,vec2(1)))) rgb = adjustments(rgb);
    return rgb;
}

void main()
{
    vec3 camera = fx.inverseView[3].xyz;
    vec3 ray = mat3(fx.inverseView)*vec3((2*uv-1+fx.offset.xy)/fx.projection.xy,-1);
    float depth = texture(worldDepth,uv).r;
    vec3 rgb = texture(worldColor,uv).rgb;
    if (fx.enabled.w>0)
    {
        float t = distanceAt(depth);
        vec3 light = shadow(camera+ray*t,length(ray)*t);
        if (depth>0) rgb *= light;
    }
    if (fx.enabled.x>0 && abs(ray.z)>1e-6)
    {
        float t = (env.water.x-camera.z)/ray.z;
        float dw = fx.projection.z/t + fx.projection.w;
        if (t>0 && dw>depth && dw<=1)
        {
            rgb = water(camera,ray,t,dw,rgb);
            depth = dw;
        }
    }
    gl_FragDepth = depth;
    outColor = vec4(post(rgb,depth),1);
}
