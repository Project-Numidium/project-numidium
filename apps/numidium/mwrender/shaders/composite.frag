#version 450
#extension GL_GOOGLE_include_directive : require
// Matches CompositeStage. Water views blend foreground draws between the
// surface pass and final post processing, before scaling to the output size.
layout(constant_id=0) const int stage = 0;
layout(location=0) in vec2 uv;
layout(location=0) out vec4 outColor;
layout(set=1,binding=0) uniform Frame
{
    mat4 inverseView, view;
    vec4 projection, offset, enabled, adjust, bloom, grade;
    mat4 previousFromCurrent;
    vec4 reconstruction;
} fx;
#define LIGHT_BINDING 1
#include "lighting.glsl"
layout(set=1,binding=2) uniform Environment
{
    vec4 sky, cloud, weather, water, rotation, rippleCount, ripples[32], sunSpecular;
} env;
layout(set=1,binding=3) uniform sampler2D worldColor;
layout(set=1,binding=4) uniform sampler2D worldDepth;
layout(set=1,binding=5) uniform sampler2D mirrorColor;
layout(set=1,binding=8) uniform sampler2D surfaceMap;
layout(set=1,binding=9) uniform sampler2D lastColor;
layout(set=1,binding=10) uniform sampler2D lastDepth;
layout(set=1,binding=11) uniform sampler2D bloomTexture;

#include "environment.glsl"
#include "../../../../files/shaders/lib/water/fresnel.glsl"
#include "rain.glsl"

float distanceAt(float depth)
{
    return fx.projection.z / max(1e-8,depth-fx.projection.w);
}

vec3 highlights(vec3 eye, vec3 normal)
{
    vec3 specular = vec3(0);
    vec3 reflection = reflect(normalize(eye),normal);
    int remaining = int(scene.sun.w);
    LightList candidates = lightsAt(eye);
    for (int i=nextLight(candidates); i<int(scene.directionCount.w); i=nextLight(candidates))
    {
        vec4 light = scene.lights[2*i];
        vec3 delta = light.xyz-eye;
        float d = length(delta)/light.w;
        if (d>=1) continue;
        float edge = max(0.0,(d-.75)*4);
        float fade = 1-edge*edge;
        specular += sceneColor(max(scene.lights[2*i+1].rgb,vec3(0))) * (fade*fade/max(.001,3*d))
            * pow(max(0,dot(reflection,normalize(delta))),256);
        if (--remaining == 0) break;
    }
    return 1.5*specular;
}

vec3 water(vec3 camera, vec3 ray, float t, float depth, vec3 below)
{
    vec3 dir = normalize(ray);
    vec3 eye = mat3(fx.view)*ray*t;
    Fog fog = computeFog(eye,true,uv);
    float light = visibility(eye,mat3(fx.view)[2]);
    vec3 sunDirection = mat3(fx.inverseView)*scene.directionCount.xyz;
    vec2 pos = camera.xy + ray.xy*t;
    if (env.rippleCount.w > 0)
    {
        vec4 surface = texture(surfaceMap, pos * vec2(1,-1) * env.rippleCount.z);
        vec3 lighting = ambientLight(scene.ambient.rgb,mat3(fx.view)[2]) + sceneColor(scene.sun.rgb) * light * max(sunDirection.z,0);
        vec3 color = encode(sceneColor(surface.rgb)*lighting*fog.scale + fog.offset);
        return mix(below,color,clamp(surface.a*env.rippleCount.y,0,1));
    }
    // Match the world-space bands of the compatibility water material.
    vec2 waveUV = pos * (3.0*75.0/(8192.0*5.0));
    const float scales[6] = float[](.05,.1,.25,.5,1,2);
    const float speeds[6] = float[](.04,.08,.07,.09,.4,.7);
    const vec2 drift[6] = vec2[](vec2(-.015,-.005),vec2(.02,.015),vec2(-.04,-.03),
        vec2(.03,.04),vec2(-.02,.1),vec2(.1,-.06));
    vec3 previous = vec3(0,0,1), sum = vec3(0), scatter = vec3(0), midWave = vec3(0);
    float rain = clamp(env.weather.w,0,1);
    for (int i=0; i<6; ++i)
    {
        vec2 coord = waveUV*scales[i] + (vec2(.1,-.16)*speeds[i]+drift[i])*env.water.y
            - .05*previous.xy/max(.05,previous.z);
        // Use the undistorted footprint so dependent wave offsets do not
        // cause abrupt mip changes on adjacent pixels at grazing angles.
        previous = textureGrad(surfaceMap,coord,dFdx(waveUV)*scales[i],dFdy(waveUV)*scales[i]).rgb*2-1;
        vec3 wave = previous*(1+rain*float(i/2));
        sum += wave;
        scatter += wave*(i<2 ? .5 : (i<4 ? .2 : .1));
        if (i==2) midWave = previous;
    }
    vec4 drops = rain > .01 ? rainCombined(pos/1000,env.water.y)*rain : vec4(0);
    vec3 ripple = drops.xyz*100;
    for (int i=0; i<int(env.rippleCount.x); ++i)
    {
        vec3 impulse = env.ripples[i].xyz;
        vec2 radial = pos-impulse.xy;
        float r = length(radial);
        float front = r-impulse.z*85;
        float amplitude = (1-smoothstep(0,2,impulse.z))*exp(-front*front*.002);
        ripple.xy -= 2*amplitude*cos(front*.45)*radial/max(1,r);
    }
    float bump = mix(.5,2.5,rain);
    vec3 n = normalize((sum+ripple)*vec3(-bump,-bump,1));
    bool submerged = env.water.z > .5;
    float fresnel = clamp(fresnel_dielectric(dir,n,submerged ? 1/1.333 : 1.333),0,1);
    vec2 distortion = n.xy*vec2(.1,-.1);
    vec3 reflected = mix(sceneColor(scene.fog.rgb),sceneColor(env.sky.rgb),clamp(reflect(dir,n).z*2,0,1));
    if (fx.enabled.y>0)
    {
        vec2 coord = uv+distortion;
        coord.x = 1-coord.x;
        reflected = readTarget(textureLod(mirrorColor,coord,0).rgb);
    }
    reflected = reflected*fog.scale+fog.offset;

    // Geometry behind the surface already has distance and water-depth fog.
    float thickness = max(0,distanceAt(textureLod(worldDepth,uv,0).r)-t);
    vec2 coord = uv;
    if (fx.enabled.z>0)
    {
        vec2 displaced = uv-distortion*clamp(thickness/300,0,1);
        if (textureLod(worldDepth,displaced,0).r < depth) coord = displaced;
    }
    vec3 raw = readTarget(coord == uv ? below : textureLod(worldColor,coord,0).rgb);
    vec3 refracted = raw;
    float sunFade = length(scene.ambient.rgb);
    if (submerged) refracted = min(raw*1.5,vec3(1));
    else if (textureLod(worldDepth,coord,0).r == 0)
        refracted = sceneColor(waterColor*sunFade)*fog.scale+fog.offset;

    vec3 specNormal = normalize(n*vec3(5,5,1));
    float phong = max(dot(reflect(dir,specNormal),sunDirection),0);
    float sunVisibility = clamp(env.sunSpecular.a/.15,0,1)*light;
    float specular = clamp(1.5*pow(atan(phong*1.55),256),0,1)*sunVisibility;
    if (fx.offset.z > 0 && sunDirection.z > 0)
    {
        vec3 sn = normalize((scatter+ripple)*vec3(-bump,-bump,1));
        vec3 color = mix(vec3(0,.4,0),vec3(0,1,.95),1-exp(-sunDirection.z*vec3(.45,.55,.68)));
        float lambert = max(dot(sunDirection,sn)*.7+.3,0);
        float angle = max(dot(reflect(sunDirection,sn),dir)*2-1.2,0);
        float amount = lambert*angle*.3*sunFade*(1-exp(-sunDirection.z))*sunVisibility;
        refracted = mix(refracted,sceneColor(color)*fog.scale+fog.offset,amount);
    }
    float rainSpec = abs(drops.w)*mix(max(0,mix(-.3,1,sunFade)),1,.05)*.5*clamp(fresnel*6+specular,0,1);
    vec3 rgb = mix(refracted,reflected,fresnel)
        + (specular*sceneColor(env.sunSpecular.rgb) + rainSpec + highlights(eye,mat3(fx.view)*specNormal))*fog.scale;
    if (fx.offset.w > 0)
    {
        float factor = mix(abs(dir.z),1,.2);
        float shore = (thickness*factor-(midWave.x+rain*drops.x+.15)*8)*min(1,1000/t)*factor;
        rgb = mix(raw,rgb,clamp(mix(shore,1,clamp(t/6200,0,1)),0,1));
    }
    return encode(rgb);
}

const vec3 luma = vec3(.2126,.7152,.0722);

// AgX-style log shaper and polynomial sigmoid. Inset toward neutral before
// compressing highlights, then restore chroma in display space.
vec3 filmic(vec3 c)
{
    vec3 inset = mix(c,vec3(dot(c,luma)),.15);
    vec3 x = clamp((log2(max(inset,vec3(.00018)))+12.47393)/16.5,0,1);
    vec3 y = (((((15.5*x-40.14)*x+31.96)*x-6.868)*x+.4298)*x+.1191)*x-.00232;
    vec3 display = mix(vec3(dot(y,luma)),y,1/.85);
    return pow(max(display,vec3(0)),vec3(2.2));
}

// Preserve hue through the shoulder. Only the final pass converts to the
// swapchain encoding, before drawing the ungraded UI and first-person layer.
vec3 toneMap(vec3 rgb)
{
    if (!hdr()) return rgb;
    rgb = max(rgb,vec3(0))*atmosphere.lighting.z;
    rgb *= vec3(1+.28*fx.grade.w,1,1-.28*fx.grade.w);
    // Lift shadow detail without adding a pedestal to true black.
    rgb += (.006+.014*fx.bloom.w)*rgb/(.0025+rgb);
    vec3 exposed = rgb;
    float peak = max(rgb.r,max(rgb.g,rgb.b));
    const float knee = .65;
    float excess = max(0,peak-knee);
    float mapped = knee + excess*(1-knee)/(1-knee+excess);
    rgb *= mapped/max(knee,peak);
    if (fx.grade.x > 0) rgb = mix(rgb,filmic(exposed),fx.grade.x);
    if (fx.grade.y != 1) rgb = .18*pow(rgb/.18,vec3(fx.grade.y));
    if (fx.grade.z != 1) rgb = clamp(mix(vec3(dot(rgb,luma)),rgb,fx.grade.z),0,1);
    return scene.range.z > .5 ? rgb : linearToDisplay(rgb);
}

vec3 adjustments(vec3 rgb)
{
    return pow(max(vec3(0),(rgb-.5)*fx.adjust.y+.5),vec3(1/fx.adjust.x));
}

vec3 post(vec3 rgb, float depth)
{
    if (fx.adjust.z>0) return vec3(clamp(distanceAt(depth)*fx.adjust.z/max(1,scene.range.y),0,1));
    if (fx.bloom.x > 0) rgb += texture(bloomTexture,uv).rgb*fx.bloom.x;
    rgb = toneMap(rgb);
    if (any(notEqual(fx.adjust.xy,vec2(1)))) rgb = adjustments(rgb);
    return rgb;
}

vec3 reconstruct(float depth)
{
    vec3 current = texture(worldColor,uv).rgb;
    if (fx.reconstruction.xy == vec2(0)) return current;
    vec2 pixel = 1.0 / textureSize(worldColor,0);
    vec3 lo = current, hi = current, total = vec3(0);
    const vec2 offsets[] = vec2[](vec2(1,0),vec2(0,1),vec2(-1,0),vec2(0,-1));
    for (int i=0; i<4; ++i)
    {
        vec3 c = textureLod(worldColor,uv+offsets[i]*pixel,0).rgb;
        lo = min(lo,c);
        hi = max(hi,c);
        total += c;
    }
    // Recover contrast lost to bilinear upsampling without introducing halos.
    if (fx.reconstruction.y>0)
        current = clamp(current + .35*(current-total*.25),lo,hi);
    if (fx.reconstruction.x==0 || depth<=0) return current;
    vec4 previous = fx.previousFromCurrent * vec4(uv*2-1,depth,1);
    if (previous.w<=0) return current;
    vec3 p = previous.xyz / previous.w;
    if (any(greaterThan(abs(p.xy),vec2(1))) || p.z<=0 || p.z>1) return current;
    vec2 coord = p.xy*.5+.5;
    float old = textureLod(lastDepth,coord,0).r;
    if (abs(p.z-old) > max(1e-6,.015*p.z)) return current;
    vec3 history = clamp(textureLod(lastColor,coord,0).rgb,lo,hi);
    float motion = length((coord-uv)/pixel);
    return mix(current,history,.5*(1-smoothstep(1,20,motion)));
}

// Reconstruct from reverse depth. Sample texel centres so a flat or sloped
// receiver does not occlude itself, including at reduced render scales.
vec3 eyeAt(vec2 coord, float depth)
{
    return vec3((2*coord-1+fx.offset.xy)/fx.projection.xy,-1)*distanceAt(depth);
}

float nearbyShading(float depth)
{
    vec2 strength = fx.reconstruction.zw;
    if (depth <= 0 || strength == vec2(0)) return 1;
    vec2 size = textureSize(worldDepth,0);
    vec2 center = (floor(uv*size)+.5)/size;
    vec3 eye = eyeAt(center,depth);
    float fade = 1-smoothstep(600,1800,-eye.z);
    fade *= smoothstep(0,2,min(min(center.x,1-center.x)*size.x,min(center.y,1-center.y)*size.y));
    if (fade <= 0) return 1;

    // Use the closer neighbour on each axis for a one-sided normal at
    // silhouettes. Avoid crossing from a foreground surface into the sky.
    vec2 dx = vec2(1/size.x,0), dy = vec2(0,1/size.y);
    vec3 left = eye-eyeAt(center-dx,textureLod(worldDepth,center-dx,0).r);
    vec3 right = eyeAt(center+dx,textureLod(worldDepth,center+dx,0).r)-eye;
    vec3 up = eye-eyeAt(center-dy,textureLod(worldDepth,center-dy,0).r);
    vec3 down = eyeAt(center+dy,textureLod(worldDepth,center+dy,0).r)-eye;
    vec3 normal = cross(abs(up.z)<abs(down.z) ? up : down,abs(left.z)<abs(right.z) ? left : right);
    normal *= inversesqrt(max(1e-12,dot(normal,normal)));
    if (dot(normal,eye)>0) normal = -normal;
    float ao = 0;
    if (strength.x > 0)
    {
        // Fixed, interleaved radii avoid frame noise and preserve thin detail.
        const vec2 kernel[] = vec2[](vec2(.18,0),vec2(-.21,.2),vec2(.03,-.4),vec2(.32,.42),
            vec2(-.61,-.11),vec2(.61,-.39),vec2(-.22,.82),vec2(-.44,-.85));
        float pixels = clamp(9*abs(fx.projection.y)*size.y/-eye.z,3,36);
        for (int i=0; i<8; ++i)
        {
            vec2 coord = center+round(kernel[i]*pixels)/size;
            if (any(greaterThan(abs(coord-.5),vec2(.5)))) continue;
            vec3 delta = eyeAt(coord,textureLod(worldDepth,coord,0).r)-eye;
            float d2 = dot(delta,delta);
            float horizon = (dot(delta,normal)-.15)*inversesqrt(max(.01,d2));
            ao += max(0,horizon-.08)*max(0,1-d2/(24*24));
        }
    }
    vec3 sun = scene.directionCount.xyz;
    float direct = strength.y*smoothstep(.05,.35,dot(normal,sun))
        * clamp(dot(scene.sun.rgb,vec3(.3,.6,.1))*2,0,1);
    float contact = 0;
    if (direct > 0)
    {
        // March only a short segment towards the light. Reject distant
        // foreground occluders and fade hits as the ray leaves the screen.
        for (int i=1; i<=5; ++i)
        {
            float t = float(i*i)*.48;
            vec3 point = eye+sun*t;
            if (point.z >= 0) break;
            vec2 coord = .5*(point.xy*fx.projection.xy/-point.z-fx.offset.xy+1);
            float edge = .5-max(abs(coord.x-.5),abs(coord.y-.5));
            if (edge <= 0) break;
            // Account for the actual sample centre on grazing receivers.
            coord = (floor(coord*size)+.5)/size;
            vec3 sampleEye = eyeAt(coord,textureLod(worldDepth,coord,0).r);
            float gap = -point.z+sampleEye.z;
            float hit = smoothstep(.2,.6,gap)*(1-smoothstep(2,5,gap));
            hit *= smoothstep(.08,.3,dot(normal,sampleEye-eye));
            contact = max(contact,hit*(1-t/16)*smoothstep(0,.02,edge));
        }
    }
    return 1-fade*min(.6,ao*(strength.x/8)+contact*direct);
}

// Bilinear taps make a compact tent at each scale. Threshold each footprint
// before averaging so small emissive details survive the first reduction.
vec3 bloomTap(vec2 p)
{
    vec3 c = textureLod(worldColor,p,0).rgb;
    if (stage != 4) return c;
    c = clamp(c,vec3(0),vec3(16));
    float brightness = max(c.r,max(c.g,c.b));
    float knee = max(.001,.5*fx.bloom.y);
    float soft = clamp(brightness-fx.bloom.y+knee,0,2*knee);
    float weight = max(brightness-fx.bloom.y,soft*soft/(4*knee))/max(.0001,brightness);
    return c*weight;
}

vec3 bloomFilter()
{
    vec2 d = (stage == 4 ? .5 : .75)/textureSize(worldColor,0);
    vec3 filtered = .25*(bloomTap(uv+d)+bloomTap(uv-d)
        +bloomTap(uv+vec2(d.x,-d.y))+bloomTap(uv-vec2(d.x,-d.y)));
    if (stage == 4 && textureLod(worldDepth,uv,0).r == 0) filtered *= .35;
    if (stage == 6) filtered = mix(texture(bloomTexture,uv).rgb,filtered,fx.bloom.z);
    return filtered;
}

void main()
{
    if (stage >= 4)
    {
        outColor = vec4(bloomFilter(),1);
        gl_FragDepth = 0;
        return;
    }
    vec3 camera = fx.inverseView[3].xyz;
    vec3 ray = mat3(fx.inverseView)*vec3((2*uv-1+fx.offset.xy)/fx.projection.xy,-1);
    float depth = texture(worldDepth,uv).r;
    if (stage == 3)
    {
        outColor = texture(worldColor,uv);
        gl_FragDepth = depth;
        return;
    }
    if (stage == 2)
    {
        gl_FragDepth = depth;
        outColor = vec4(post(texture(worldColor,uv).rgb,depth),1);
        return;
    }
    vec3 rgb = reconstruct(depth);
    bool surface = false;
    if (fx.enabled.x>0 && abs(ray.z)>1e-6)
    {
        float t = (env.water.x-camera.z)/ray.z;
        float dw = fx.projection.z/t + fx.projection.w;
        if (t>0 && dw>depth && dw<=1)
        {
            rgb = water(camera,ray,t,dw,rgb);
            depth = dw;
            surface = true;
        }
    }
    // Apply once, before the foreground transparent bin and tone mapping.
    if (!surface) rgb *= nearbyShading(depth);
    gl_FragDepth = depth;
    outColor = vec4(stage == 1 ? rgb : post(rgb,depth),1);
}
