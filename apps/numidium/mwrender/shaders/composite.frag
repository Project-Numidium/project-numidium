#version 450
#extension GL_GOOGLE_include_directive : require
// Matches CompositeStage. Water views blend foreground draws between the
// surface pass and final post processing, before scaling to the output size.
layout(constant_id=0) const int stage = 0;
layout(location=0) in vec2 uv;
layout(location=0) out vec4 outColor;
#include "frame.glsl"
layout(set=1,binding=3) uniform sampler2D worldColor;
layout(set=1,binding=4) uniform sampler2D worldDepth;
layout(set=1,binding=5) uniform sampler2D mirrorColor;
layout(set=1,binding=8) uniform sampler2D surfaceMap;
layout(set=1,binding=9) uniform sampler2D lastColor;
layout(set=1,binding=10) uniform sampler2D lastDepth;
layout(set=1,binding=11) uniform sampler2D bloomTexture;
layout(set=1,binding=12) uniform sampler2D medium;
layout(set=1,binding=13) uniform sampler2D meter;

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
        vec3 l = normalize(delta);
        float cone = scene.lights[2*i+1].w > 0 ? spotFactor(i,eye,l) : 1.;
        if (cone <= 0) continue;
        specular += sceneColor(max(scene.lights[2*i+1].rgb,vec3(0))) * localFalloff(d)
            * pow(max(0,dot(reflection,l)),256) * cone;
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
        vec3 lighting = ambientLight(scene.ambient.rgb,mat3(fx.view)[2]) + directLight() * light * max(sunDirection.z,0);
        vec3 color = encode(sceneColor(surface.rgb)*lighting*fog.scale + fog.offset);
        return mix(below,color,clamp(surface.a*env.rippleCount.y,0,1));
    }
    // Match the world-space bands of the compatibility water material.
    const float waveScale = 3.0*75.0/(8192.0*5.0);
    vec2 waveUV = pos * waveScale;
    // Ray-plane differentials are valid even along a shoreline where the
    // other lanes of the derivative quad may not be rendering water.
    vec2 stepRay = 2./(fx.projection.xy*textureSize(worldDepth,0));
    vec3 dx = fx.inverseView[0].xyz*stepRay.x;
    vec3 dy = fx.inverseView[1].xyz*stepRay.y;
    vec2 footprintX = (dx.xy-ray.xy*(dx.z/ray.z))*(waveScale*t);
    vec2 footprintY = (dy.xy-ray.xy*(dy.z/ray.z))*(waveScale*t);
    float footprint = max(length(footprintX),length(footprintY));
    float distant = smoothstep(0,.18,fx.optics.z)*smoothstep(.025,.35,footprint);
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
        previous = textureGrad(surfaceMap,coord,footprintX*scales[i],footprintY*scales[i]).rgb*2-1;
        // Damp unresolved slopes before they displace the next wave band.
        previous.xy *= 1-distant*smoothstep(.015,.15,footprint*scales[i]);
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
    float bump = mix(.5,2.5,rain)*fx.optics.y;
    vec3 n = normalize((sum+ripple)*vec3(-bump,-bump,1));
    bool submerged = env.water.z > .5;
    float fresnel = clamp(fresnel_dielectric(dir,n,submerged ? 1/1.333 : 1.333),0,1);
    vec2 distortion = vec2(n.x,-n.y)*fx.jitter.z*(1-.55*distant);
    vec3 reflected;
    if (fx.enabled.y>0)
    {
        // The mirror camera covers the entire distorted footprint, including
        // blur taps beyond the screen edges. Its horizontal axis is reversed.
        float rough = mix(fx.optics.z,.8,distant*.65);
        vec2 coord = .5 + (uv - fx.jitter.xy + distortion - .5)*vec2(-1,1)*fx.enabled.y;
        reflected = readTarget(textureLod(mirrorColor,coord,0).rgb);
        if (rough > 0)
        {
            // Average a small footprint in reflection texels, wider at grazing
            // angles.
            vec2 d = (1+3*rough)*(1-.5*abs(dir.z))/textureSize(mirrorColor,0);
            vec3 blur = textureLod(mirrorColor,coord+d,0).rgb + textureLod(mirrorColor,coord-d,0).rgb
                +textureLod(mirrorColor,coord+vec2(d.x,-d.y),0).rgb
                +textureLod(mirrorColor,coord-vec2(d.x,-d.y),0).rgb;
            reflected = mix(reflected,readTarget(blur*.25),rough);
        }
    }
    else
        reflected = mix(sceneColor(scene.fog.rgb),sceneColor(env.sky.rgb),clamp(reflect(dir,n).z*2,0,1));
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

    if (!submerged && fx.optics.x > 0)
    {
        // Account for oblique paths through the water column, with a smooth
        // shallow transition and more absorption at longer wavelengths.
        float travel = min(1600,thickness*length(ray));
        vec3 transmittance = exp(-vec3(.006,.0026,.0019)*travel*fx.optics.x);
        vec3 scatterLight = sceneColor(scene.ambient.rgb)+.28*directLight()*light*max(sunDirection.z,0);
        vec3 deep = vec3(.028,.13,.155)*scatterLight*fog.scale+fog.offset;
        refracted = mix(deep,refracted,transmittance);
    }

    vec3 specNormal = normalize(vec3(n.xy*mix(5,1.5,distant),n.z));
    float phong = max(dot(reflect(dir,specNormal),sunDirection),0);
    float sunVisibility = clamp(env.sunSpecular.a/.15,0,1)*light;
    float specular = clamp(1.5*pow(atan(phong*1.55),256),0,1)*sunVisibility;
    if (fx.optics.z > 0 && !submerged)
    {
        float alignment = max(0,dot(reflect(dir,n),sunDirection));
        float sheen = pow(alignment,mix(180,32,fx.optics.z))*sunVisibility;
        specular = mix(specular,sheen,mix(fx.optics.z,1,distant));
    }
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
        + (specular*directColor(sceneColor(env.sunSpecular.rgb),fx.cycle) + rainSpec + highlights(eye,mat3(fx.view)*specNormal))*fog.scale;
    if (fx.offset.w > 0)
    {
        float factor = mix(abs(dir.z),1,.2);
        float shore = (thickness*factor-(midWave.x+rain*drops.x+.15)*8)*min(1,1000/t)*factor;
        rgb = mix(raw,rgb,clamp(mix(shore,1,clamp(t/6200,0,1)),0,1));
    }
    return encode(rgb);
}

const vec3 luma = vec3(.2126,.7152,.0722);
#include "volumes.glsl"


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
    float lift = (.006+.014*fx.bloom.w)*(1-.84*fx.cycle.z);
    rgb += lift*rgb/(.0025+rgb);
    vec3 exposed = rgb;
    float peak = max(rgb.r,max(rgb.g,rgb.b));
    const float knee = .65;
    float excess = max(0,peak-knee);
    float mapped = knee + excess*(1-knee)/(1-knee+excess);
    rgb *= mapped/max(knee,peak);
    if (fx.grade.x > 0) rgb = mix(rgb,filmic(exposed),fx.grade.x);
    if (atmosphere.response.z > 0)
    {
        // Split the tones after highlight compression. Keep whites neutral
        // and protect already saturated emissive highlights.
        float y = dot(rgb,luma);
        float shade = 1-smoothstep(.005,.16,y);
        float sun = smoothstep(.12,.48,y)*(1-smoothstep(.52,1,y));
        vec3 balance = shade*vec3(-.11,-.03,.14) + sun*vec3(.15,.025,-.16);
        rgb *= 1 + balance*atmosphere.response.z*(.38+.96*fx.cycle.x);
    }
    // Low sun can push all channels onto the shoulder at once. Recover
    // the original hue progressively, before the final saturation control.
    if (fx.cycle.x > 0 && fx.grade.x > 0)
    {
        vec3 hue = exposed/max(.001,peak);
        float strength = smoothstep(.18,1.6,peak)*fx.cycle.x*fx.grade.x;
        rgb *= mix(vec3(1),sqrt(hue),.44*strength);
    }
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
    if (fx.lens.x > 0 || fx.lens.y > 0 || fx.lens.z > 0)
        rgb = cameraResponse(rgb);
    rgb = toneMap(rgb);
    if (any(notEqual(fx.adjust.xy,vec2(1)))) rgb = adjustments(rgb);
    if (fx.monochromeTint.w > 0)
    {
        vec3 display = scene.range.z > .5 ? linearToDisplay(rgb) : rgb;
        display = clamp(dot(display,luma)*fx.monochromeTint.rgb, 0., 1.);
        rgb = scene.range.z > .5 ? mix(display/12.92,pow((display+.055)/1.055,vec3(2.4)),
            greaterThan(display,vec3(.04045))) : display;
    }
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

// Raster samples move each frame, but the history and output grid do not.
// Reconstruct current colour at the unjittered pixel centre. Reproject using
// the stable camera matrices so the previous result is never shifted twice.
vec3 temporalResolve(float depth)
{
    vec2 pixel = 1./textureSize(worldColor,0);
    vec2 sampleUV = uv+fx.jitter.xy;
    vec3 current = textureLod(worldColor,sampleUV,0).rgb;
    if (fx.reconstruction.x == 0) return current;
    vec4 clip = fx.previousFromCurrent*vec4(2*uv-1,depth,1);
    if (clip.w <= 0) return current;
    vec3 p = clip.xyz/clip.w;
    vec2 coord = .5*p.xy+.5;
    if (p.z < -1e-7 || p.z > 1 || any(greaterThan(abs(coord-.5),.5-.5*pixel))) return current;
    float motion = length((coord-uv)/pixel);
    float oldDepth = textureLod(lastDepth,coord,0).r;
    float error = abs(oldDepth-p.z)/max(p.z,1e-7);
    float moving = smoothstep(.02,1,motion);
    if (moving == 1 && error >= .02) return current;

    vec3 center = textureLod(worldColor,uv,0).rgb;
    vec3 sum = center, squares = center*center;
    vec3 low = center, high = center;
    const vec2 crossUV[] = vec2[](vec2(-1,0),vec2(1,0),vec2(0,1),vec2(0,-1));
    for (int i=0; i<4; ++i)
    {
        vec3 c = textureLod(worldColor,uv+crossUV[i]*pixel,0).rgb;
        sum += c;
        squares += c*c;
        low = min(low,c);
        high = max(high,c);
    }
    vec3 mean = .2*sum;
    vec3 sigma = sqrt(max(.2*squares-mean*mean,vec3(0)));
    vec3 history = textureLod(lastColor,coord,0).rgb;
    // A subpixel silhouette can alternate between sky and geometry without
    // a disocclusion. Keep its coverage while stationary, but clip stale
    // colours even then, so moving actors cannot leave long trails.
    float clipWidth = mix(2.,1.4,moving);
    vec3 bounded = clamp(history,max(low,mean-clipWidth*sigma),min(high,mean+clipWidth*sigma));
    float change = abs(dot(bounded-current,luma))/(.03+dot(high,luma));
    float trust = 1-moving*smoothstep(.003,.02,error);
    trust *= 1-.8*smoothstep(1,24,motion);
    trust *= 1-.85*moving*smoothstep(.15,.7,change);
    return mix(current,bounded,min(.92,fx.shading.w)*trust);
}

// Five bilinear samples approximate a separable Catmull-Rom filter. Omit
// the four small corner weights and renormalize for constant colours.
vec3 cubicReconstruction(vec2 pixel)
{
    vec2 base = floor(uv/pixel-.5)+.5;
    vec2 f = uv/pixel-base;
    vec2 left = -.5*f*(1-f)*(1-f);
    vec2 right = -.5*f*f*(1-f);
    vec2 middle = 1-left-right;
    vec2 mid = (base+f*(.5+f*(2-1.5*f))/middle)*pixel;
    vec2 lo = (base-1)*pixel;
    vec2 hi = (base+2)*pixel;
    vec3 value = textureLod(worldColor,mid,0).rgb*(middle.x*middle.y)
        + textureLod(worldColor,vec2(lo.x,mid.y),0).rgb*(left.x*middle.y)
        + textureLod(worldColor,vec2(hi.x,mid.y),0).rgb*(right.x*middle.y)
        + textureLod(worldColor,vec2(mid.x,lo.y),0).rgb*(middle.x*left.y)
        + textureLod(worldColor,vec2(mid.x,hi.y),0).rgb*(middle.x*right.y);
    return value/(1-(left.x+right.x)*(left.y+right.y));
}

// Edge-directed smoothing and bounded contrast recovery share the four
// diagonal taps. Run after water and before tonemapping and display NFX.
vec3 filterDetail(vec3 center)
{
    vec2 pixel = 1./textureSize(worldColor,0);
    vec2 d = .65*pixel;
    vec3 a = textureLod(worldColor,uv-d,0).rgb;
    vec3 b = textureLod(worldColor,uv+vec2(d.x,-d.y),0).rgb;
    vec3 c = textureLod(worldColor,uv+vec2(-d.x,d.y),0).rgb;
    vec3 e = textureLod(worldColor,uv+d,0).rgb;
    vec3 low = min(center,min(min(a,b),min(c,e)));
    vec3 high = max(center,max(max(a,b),max(c,e)));
    if (fx.detail.z > 0 && fx.shading.w > 0)
        center = clamp(cubicReconstruction(pixel),low,high);
    float contrast = dot(high-low,luma)/(.025+dot(high,luma));
    float edge = smoothstep(.18,.62,contrast);
    vec3 result = center;
    if (edge > 0 && fx.detail.x > 0)
    {
        vec2 tangent = vec2(dot(a+b-c-e,luma),dot(b+e-a-c,luma));
        float scale = max(abs(tangent.x),abs(tangent.y));
        vec2 stepUV = tangent/max(.0001,scale)*pixel*.72;
        vec3 along = .5*(textureLod(worldColor,uv+stepUV,0).rgb+textureLod(worldColor,uv-stepUV,0).rgb);
        result = mix(center,clamp(along,low,high),edge*fx.detail.x);
    }
    float gain = fx.detail.y*(1-.85*edge)*(1+.45*fx.detail.z);
    return clamp(result+gain*(center-.25*(a+b+c+e)),low,high);
}

// Reconstruct from reverse depth. Sample texel centres so a flat or sloped
// receiver does not occlude itself, including at reduced render scales.
vec3 eyeAt(vec2 coord, float depth)
{
    return vec3((2*coord-1+fx.offset.xy)/fx.projection.xy,-1)*distanceAt(depth);
}

// Measure the highest local horizon in each direction. Opposite rays
// share a slice, and repeated samples of one wall only count once.
float horizonOcclusion(vec2 center, vec2 size, vec3 eye, vec3 normal)
{
    float radius = fx.shading.x;
    float reach = clamp(.5*radius*abs(fx.projection.y)*size.y/-eye.z,3,52);
    float occlusion = 0;
    int count = int(fx.shading.y);
    for (int i=0; i<count; ++i)
    {
        float angle = (float(i)+.25)*3.14159265/float(count);
        vec2 axis = vec2(cos(angle),sin(angle));
        for (int side=-1; side<=1; side+=2)
        {
            float horizon = 0;
            for (int j=1; j<=3; ++j)
            {
                float offset = 1+reach*(float(j*j)/10);
                vec2 p = center+round(axis*(offset*side))/size;
                if (any(greaterThan(abs(p-.5),vec2(.5)))) break;
                vec3 delta = eyeAt(p,textureLod(worldDepth,p,0).r)-eye;
                float d2 = max(.01,dot(delta,delta));
                float h = (dot(delta,normal)-.12)*inversesqrt(d2)-.07;
                horizon = max(horizon,h*max(0,1-d2/(radius*radius)));
            }
            occlusion += horizon;
        }
    }
    return occlusion/(2*count);
}

vec3 depthNormal(vec2 center, vec2 size, vec3 eye)
{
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
    return normal;
}

#include "indirect.glsl"
#include "lightvolumes.glsl"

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

    vec3 normal = depthNormal(center,size,eye);
    float ao = 0;
    if (strength.x > 0 && fx.shading.x > 0)
        ao = 8*horizonOcclusion(center,size,eye,normal);
    else if (strength.x > 0)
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
        // Visit every crossed texel on the major axis. Fixed world-space
        // steps can stride right over a slim occluder, leaving parallel bands.
        // Bound the screen footprint and fade before the last sample.
        float reach = fx.shading.z;
        int steps = 5;
        float pixels = 0;
        float endZ = eye.z;
        if (reach > 0)
        {
            if (sun.z > 0) reach = min(reach,-.95*eye.z/sun.z);
            vec3 endPoint = eye+sun*reach;
            endZ = endPoint.z;
            vec2 span = projectEye(endPoint)-center;
            pixels = max(abs(span.x)*size.x,abs(span.y)*size.y);
            steps = int(min(32,floor(pixels+.5)));
        }
        for (int i=1; i<=steps; ++i)
        {
            // Preserve the original five samples for profiles without a contact reach.
            float t = float(i*i)*.48;
            if (reach > 0)
            {
                // Perspective-correct distance at the next pixel along the ray.
                float f = min(1,float(i)/pixels);
                t = reach*f*eye.z/mix(endZ,eye.z,f);
            }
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
            float falloff = 1-t/16;
            if (fx.shading.z > 0)
            {
                // Increase thickness only as the ray footprint grows.
                float bias = clamp(-point.z/(size.y*abs(fx.projection.y)),.12,.9);
                hit = smoothstep(bias,2*bias,gap)*(1-smoothstep(2+.12*t,5+.2*t,gap));
                hit *= smoothstep(.08,.32,dot(normal,sampleEye-eye));
                falloff = (1-smoothstep(.45,1,t/fx.shading.z))*(1-smoothstep(20,32,float(i)));
            }
            contact = max(contact,hit*falloff*smoothstep(0,.02,edge));
            if (contact >= 1) break;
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
    if (stage >= 8)
    {
        gl_FragDepth = 0;
        if (stage == 8) outColor = fillFroxel();
        else if (stage == 9) outColor = integrateVolume();
        else if (stage == 10) outColor = measureLight();
        else if (stage == 11) outColor = updateProbe();
        else if (stage == 12) outColor = traceLighting();
        else if (stage == 15) outColor = scatterGrid();
        else if (stage == 16) outColor = integrateScatter();
        else outColor = areaEmitter();
        return;
    }
    if (stage == 7)
    {
        gl_FragDepth = textureLod(worldDepth,uv,0).r;
        outColor = vec4(temporalResolve(gl_FragDepth),1);
        return;
    }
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
        vec3 color = texture(worldColor,uv).rgb;
        if (fx.detail.x > 0 || fx.detail.y > 0) color = filterDetail(color);
        outColor = vec4(post(color,depth),1);
        return;
    }
    vec3 rgb = fx.shading.w > 0 ? texture(worldColor,uv).rgb : reconstruct(depth);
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
    if (fx.optics.w > 0)
    {
        // Use the nearer of the exit surface and the scene. The game already
        // applies underwater visibility, so only add the spectral component.
        float path = min(2500,distanceAt(depth)*length(ray));
        vec3 transmission = exp(-path*fx.optics.w*vec3(.0024,.0011,.00075));
        float upward = clamp(normalize(ray).z*.5+.5,0,1);
        vec3 haze = sceneColor(scene.fog.rgb)*vec3(.5,.97,1.12)
            + sceneColor(scene.ambient.rgb)*vec3(.015,.065,.083)*upward;
        rgb = mix(haze,rgb,transmission);
    }
    // Apply once, before the foreground transparent bin and tone mapping.
    if (!surface)
    {
        if (fx.trace.x > 0 && depth > 0) rgb += resolveLighting(depth);
        rgb *= nearbyShading(depth);
    }
    if (fx.volume.z > 0) rgb = applyVolume(rgb,depth);
    if (fx.media.x > 0) rgb = applyScatter(rgb,depth);
    gl_FragDepth = depth;
    outColor = vec4(stage == 1 ? rgb : post(rgb,depth),1);
}
