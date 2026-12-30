#version 450
#extension GL_GOOGLE_include_directive : require
#include "frame.glsl"
#include "scattering.glsl"
layout(location=0) in vec2 uv;
layout(location=0) out vec4 outColor;
layout(set=1,binding=3) uniform sampler3D noiseVolume;
layout(set=1,binding=4) uniform sampler2D previousSky;

// World-space value noise, sampled from a repeating trilinear lattice.
// Use the same broad shapes for the view and the light's extinction path.
float noiseAt(vec3 p)
{
    return textureLod(noiseVolume,p/64.,0).r;
}

float cloudField(vec3 p, bool detail)
{
    float height = (p.z-fx.clouds.z)/4200.;
    float shape = smoothstep(0,.18,height)*(1-smoothstep(.48,1.,height));
    if (shape <= 0) return 0;
    vec3 q = vec3((p.xy-fx.drift.xy)/8500.,height*.94);
    // Shear the upper edge and break up the regular lattice before erosion.
    q.xy += vec2(.24,-.13)*height;
    q += .56*(noiseAt(q*1.85+14.)-.5);
    float field = .62*noiseAt(q)+.38*noiseAt(q*3.3+7.);
    if (detail)
    {
        field += .23*(noiseAt(q*8.3+vec3(0,0,env.water.y*.013))-.5);
        field += .13*(noiseAt(q*19.5)-.5);
        if (fx.drift.z >= 2) field += .06*(noiseAt(q*42.)-.5);
    }
    float edge = .84-.64*fx.clouds.x+.18*(1-shape);
    return smoothstep(edge,edge+.105,field)*shape;
}

void main()
{
    // Inverse stereographic projection. The same hemisphere serves the
    // camera, reflected view, sky blending target and cloud shadow lookups.
    vec2 disk = uv*2-1;
    float r2 = dot(disk,disk);
    vec3 ray = vec3(2*disk,1-r2)/(1+r2);
    outColor = vec4(0);
    if (ray.z < .015 || fx.clouds.x <= 0 || fx.clouds.y <= 0) return;
    vec3 eye = fx.inverseView[3].xyz;
    float begin = max(0,(fx.clouds.z-eye.z)/ray.z);
    float end = min(180000.,(fx.clouds.z+4200-eye.z)/ray.z);
    if (end <= begin) return;
    int steps = 6 + int(fx.drift.z)*6;
    float stride = (end-begin)/steps;
    float phase = sunPhase(dot(ray,fx.sun.xyz));
    vec3 sky = max(env.sky.rgb,vec3(0));
    vec3 tint = max(env.cloud.rgb,vec3(0));
    vec3 fill = mix(sky*sky,tint*tint,.65);
    float mu = dot(ray,fx.sun.xyz);
    fill = horizonColor(fill,mu,ray.z,fx.cycle);
    fill *= 1-.36*fx.cycle.x;
    vec3 sun = directColor(scene.sun.rgb*scene.sun.rgb,fx.cycle)*fx.sun.w;
    float rim = fx.cycle.w*(.26+.74*fx.cycle.x)*(.15+.85*max(0,mu));
    float optical = fx.clouds.y/1010.;
    vec3 sum = vec3(0);
    float transmittance = 1;
    for (int i=0; i<steps; ++i)
    {
        // This hemisphere is shared by every view. Only wind and camera
        // motion should change the cloud field sampled along a fixed ray.
        vec3 p = eye+ray*(begin+stride*(float(i)+.5));
        float density = cloudField(p,true);
        if (density <= .001) continue;
        float h = clamp((p.z-fx.clouds.z)/4200.,0,1);
        float shadow = 0;
        if (fx.clouds.w > 0 && fx.sun.w > 0)
        {
            shadow = 800*cloudField(p+fx.sun.xyz*400,false)
                + 1850*cloudField(p+fx.sun.xyz*1675,false);
            if (fx.drift.z >= 2) shadow += 2650*cloudField(p+fx.sun.xyz*3900,false);
        }
        // The top quality samples the long path through the next bank at low sun.
        if (fx.drift.z >= 3 && rim > 0 && fx.sun.w > 0)
            shadow += 4200*cloudField(p+fx.sun.xyz*7400,false);
        float light = exp(-shadow*optical);
        vec3 lit = fill*(.19+.85*h+.23*light)+sun*light*(.74+phase*(2.2-density));
        float edge = (1-density)*light;
        lit *= 1-rim*.68*(1-light)*(1-h);
        lit += sun*rim*edge*(1.25+3.5*phase);
        float alpha = 1-exp(-density*stride*optical);
        sum += transmittance*alpha*mix(fill,lit,fx.clouds.w);
        transmittance *= 1-alpha;
        if (transmittance < .015) break;
    }
    // A higher, wind-sheared ice layer travels independently above the bank.
    if (fx.drift.z >= 2 && transmittance > .02)
    {
        float t = (fx.clouds.z+10400-eye.z)/ray.z;
        vec2 pos = (eye.xy+ray.xy*t-fx.drift.xy*1.55)/vec2(23000,4900);
        vec3 q = vec3(pos,10.);
        q.y += 1.4*noiseAt(q*.67);
        float trails = .65*noiseAt(q)+.35*noiseAt(q*3.);
        float ice = smoothstep(.58,.87,trails)*fx.clouds.x*fx.clouds.y*step(0,t);
        sum += transmittance*ice*(fill+.25*sun);
        transmittance *= 1-ice;
    }
    float horizon = mix(.26,.155,fx.cycle.x);
    vec4 result = vec4(sum,1-transmittance)*smoothstep(.07,horizon,ray.z);
    // Accumulate in world direction, independent of camera rotation and TAA.
    if (fx.volume.w > 0)
    {
        vec4 old = textureLod(previousSky,uv,0);
        result = mix(result,old,.78*(1-smoothstep(.08,.48,abs(old.a-result.a))));
    }
    outColor = result;
}
