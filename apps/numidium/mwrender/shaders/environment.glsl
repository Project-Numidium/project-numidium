#include "scattering.glsl"

// All shadow and point-light coordinates use the main camera's eye space.
// The reflection camera has a different eye and horizontal basis.
layout(set=0,binding=0) uniform ViewEnvironment
{
    vec4 fogMode; // radial, exponential, far plane, sky blend start (negative disables)
    vec4 waterPlane;
    vec4 viewport; // inverse dimensions, water enabled, reflection
    vec4 shadows; // count, limit (zero is unlimited), fade start, normal offset
    mat4 toMain;
    mat4 lightClip[8];
    vec4 lighting; // clamp, transparent water pass (-1 behind, +1 in front), exposure (0 for classic), shadow softness
    vec4 visibleSun; // main eye direction and scattering strength
    vec4 skyLight; // sky tint and hemispheric fill strength
    vec4 materialLight; // diffuse bounce, specular response, emissive boost, penumbra
    vec4 air; // aerial perspective, low mist, camera elevation
    vec4 cloudShadow; // strength, cloud base relative to eye
    vec4 worldAxis[3];
    vec4 surface; // accumulated rain, puddles, material response, parallax
    vec4 leaves; // transmission, wrap light, screen/probe reflectivity
    vec4 origin; // world camera, overhead depth layer (-1 when dry)
    vec4 cycle; // twilight, warmth, darkness, cloud rim
    vec4 response; // local lights, shaft contrast, split tone, adaptation ceiling
    vec4 moon; // eye direction and visible strength
    vec4 cones[256]; // eye axis / outer cosine, inner cosine / spill / power / shadow layer + 1
} atmosphere;
layout(set=0,binding=3) uniform sampler2D cloudSky;
layout(set=0,binding=1) uniform sampler2DArray shadowDepth;
layout(set=0,binding=2) uniform sampler2D skyColor;

// A zero spacing selects the neutral descriptor used by previews and other games.
layout(std430,set=0,binding=4) readonly buffer IrradianceField
{
    vec4 anchor, response;
    vec4 energy[];
} room;

int fieldAddress(ivec3 p,ivec3 extent)
{
    ivec3 q=ivec3(mod(vec3(p),vec3(extent)));
    return q.x+extent.x*(q.y+extent.y*q.z);
}
int majorAxis(vec3 v)
{
    vec3 d=abs(v);
    return d.x>=max(d.y,d.z)?0:d.y>=d.z?1:2;
}

// Six directional samples per free-space probe. Downweight probes when their
// recorded mean free path ends before the receiver. Fog has no preferred normal.
vec3 probeBounce(vec3 p,ivec3 offset,vec3 n)
{
    vec3 coord=(p-1.)*.5;
    ivec3 base=ivec3(floor(coord));
    vec3 f=fract(coord);
    bool volume=dot(n,n)<.01;
    vec3 light=vec3(0);
    float total=0;
    for(int i=0;i<8;++i)
    {
        ivec3 stepDir=ivec3(i&1,(i>>1)&1,i>>2);
        ivec3 q=base+stepDir;
        vec3 w=mix(1.-f,f,vec3(stepDir));
        int id=122880+6*fieldAddress(q+offset/2,ivec3(16,16,10));
        vec3 delta=p-vec3(2*q+1);
        int k=majorAxis(delta);
        float depth=room.energy[id+2*k+int(delta[k]<0)].a;
        float weight=w.x*w.y*w.z*(1.-smoothstep(depth+.1,depth+1.2,length(delta)));
        vec3 value=vec3(0);
        for(int axis=0;axis<3;++axis)
        {
            int face=id+2*axis;
            if(volume)value+=(room.energy[face].rgb+room.energy[face+1].rgb)/6.;
            else value+=room.energy[face+int(n[axis]<0)].rgb*n[axis]*n[axis];
        }
        light+=value*weight;
        total+=weight;
    }
    return light/max(.08,total);
}

vec3 worldBounce(vec3 world,vec3 normal,bool actor)
{
    if(room.anchor.w<=0)return vec3(0);
    vec3 p=(world-room.anchor.xyz)/room.anchor.w;
    vec3 edge=min(p,vec3(32,32,20)-p);
    float fade=smoothstep(1.,3.,min(edge.x,min(edge.y,edge.z)));
    if(fade<=0)return vec3(0);
    ivec3 offset=ivec3(round(room.anchor.xyz/room.anchor.w));
    float scale=room.response.z*fade;
    // Actors move independently of the static patches. Sample at the visible
    // skin depth with the actual fragment normal, including hair and gear.
    if(actor)return scale*probeBounce(p+.18*normal,offset,normal);

    // Reconstruct directly at fragment depth. Reject nearby but non-coplanar
    // patches (for example a wall behind a door), then fill gaps with probes.
    vec3 coord=p-.5;
    ivec3 base=ivec3(floor(coord));
    vec3 f=fract(coord);
    int k=majorAxis(normal);
    int side=2*k+int(normal[k]<0.);
    vec3 sum=vec3(0);
    float total=0;
    for(int i=0;i<8;++i)
    {
        ivec3 stepDir=ivec3(i&1,(i>>1)&1,i>>2);
        ivec3 q=base+stepDir;
        vec4 light=room.energy[6*fieldAddress(q+offset,ivec3(32,32,20))+side];
        if(light.a==0)continue;
        vec3 delta=coord-vec3(q);
        delta[k]-=sign(normal[k])*(light.a-1.);
        vec3 w=mix(1.-f,f,vec3(stepDir));
        float weight=w.x*w.y*w.z*(1.-smoothstep(.15,.65,abs(dot(normal,delta))));
        sum+=light.rgb*weight;
        total+=weight;
    }
    float confidence=smoothstep(.02,.45,total)*.8;
    vec3 ambient=probeBounce(p+.45*normal,offset,normal);
    return scale*mix(ambient,sum/max(total,.01),confidence);
}

vec3 surfaceBounce(vec3 position,vec3 normal,bool actor)
{
    if(room.anchor.w<=0)return vec3(0);
    mat3 world=mat3(atmosphere.worldAxis[0].xyz,atmosphere.worldAxis[1].xyz,atmosphere.worldAxis[2].xyz);
    return worldBounce(atmosphere.origin.xyz+world*position,world*normal,actor);
}

// The main eye frame is shared by the mirror, water and volume passes.
// Spill stays omnidirectional. Only the directed light casts a shadow.
float spotFactor(int i, vec3 point, vec3 toLight)
{
    vec4 axis = atmosphere.cones[2*i];
    // Unlit previews and the separate first-person pass have no cone table.
    if (axis.w <= 0) return 1.;
    vec4 shape = atmosphere.cones[2*i+1];
    float cosine = -dot(axis.xyz,toLight);
    float cone = smoothstep(axis.w,shape.x,cosine);
    float exponent = scene.lights[2*i+1].w-1.;
    if (exponent > 0 && cone > 0)
        cone *= pow(clamp(cosine,0.,1.),exponent);
    if (cone > 0 && shape.w > 0)
    {
        int layer = int(shape.w)-1;
        vec4 p = atmosphere.lightClip[layer]*vec4(point,1);
        if (p.z > 0 && p.z < p.w)
        {
            vec3 ndc = p.xyz/p.w;
            vec2 uv = .5+.5*ndc.xy;
            vec4 depths = textureGather(shadowDepth,vec3(uv,layer)).wzxy;
            vec4 visible = step(depths,vec4(ndc.z+.001));
            vec2 f = fract(uv*textureSize(shadowDepth,0).xy-.5);
            cone *= mix(mix(visible.x,visible.y,f.x),mix(visible.z,visible.w,f.x),f.y);
        }
    }
    return mix(shape.y,shape.z,cone);
}

bool hdr()
{
    return atmosphere.lighting.z > 0;
}

// Authored colours are display-referred. Keep light intensity, attenuation,
// alpha and all non-colour maps out of the transfer function.
vec3 sceneColor(vec3 c)
{
    if (!hdr()) return c;
    c = max(c,vec3(0));
    // Cubic sRGB approximation over [0,1], with linear intensity above white.
    vec3 x = min(c,vec3(1));
    return c * max(vec3(1.0/12.92),x * (x*.305306011 + .682171111) + .012522878);
}

vec3 ambientLight(vec3 color, vec3 normal)
{
    vec3 ambient = sceneColor(color);
    // Both reflected and primary normals are expressed in the main eye basis.
    float hemisphere = .5+.5*dot(normal,atmosphere.waterPlane.xyz);
    vec3 sky = sceneColor(atmosphere.skyLight.rgb);
    // The field carries directional sky irradiance inside its bounds. Keep
    // the hemisphere for the baseline ambient term and distant scenery.
    vec3 result = ambient*(1+sky*(hemisphere*atmosphere.skyLight.w));
    if (atmosphere.materialLight.x > 0)
    {
        // Approximate diffuse interreflection with two hemispheres. Scale
        // by authored ambient energy so a dark interior remains dark.
        float energy = dot(ambient,vec3(.2126,.7152,.0722));
        vec3 ground = ambient*vec3(.58,.45,.34);
        vec3 diffuseSky = energy*(vec3(.46,.68,1.05)+.32*sky);
        result += atmosphere.materialLight.x*mix(ground,diffuseSky,hemisphere);
    }
    if (atmosphere.cycle.x+atmosphere.cycle.z+atmosphere.moon.w <= 0) return result;
    // Preserve contrast between cool indirect fill and low-angle sunlight.
    result *= mix(vec3(1),vec3(.50,.54,.81),atmosphere.cycle.x);
    result *= mix(vec3(1),vec3(.18,.24,.33),atmosphere.cycle.z);
    float moon = max(dot(normal,atmosphere.moon.xyz),0)*atmosphere.moon.w;
    return result + vec3(.012,.02,.037)*moon;
}

vec3 directLight()
{
    return directColor(sceneColor(scene.sun.rgb),atmosphere.cycle);
}

float localFalloff(float d)
{
    float edge = max(0,(d-.75)*4);
    float fade = 1-edge*edge;
    if (scene.quadraticAttenuation > 0)
    {
        // Radius-normalized quadratic decay. Bound the core and taper to zero at the cutoff.
        return fade*fade/max(.125,scene.quadraticAttenuation*d*d);
    }
    float original = fade*fade/max(.001,3*d);
    // Match the authored radius and strengthen the pool near the light.
    // A finite core keeps the HDR highlight stable as geometry crosses it.
    if (atmosphere.response.x <= 0) return original;
    float smoothEdge = 1-d*d;
    float pool = .48*smoothEdge*smoothEdge/(.055+d*d);
    return mix(original,max(min(original,8),pool),atmosphere.response.x);
}

vec3 lightPower(vec3 c)
{
    return hdr() ? sign(c)*sceneColor(abs(c)) : c;
}

vec3 clampLighting(vec3 color)
{
    return !hdr() && atmosphere.lighting.x > 0 ? clamp(color,0,1) : max(color,vec3(0));
}

vec3 linearToDisplay(vec3 c)
{
    return mix(c*12.92,1.055*pow(max(c,vec3(0)),vec3(1.0/2.4))-.055,greaterThan(c,vec3(.0031308)));
}

// Reads and writes of intermediate targets stay linear throughout HDR.
vec3 readTarget(vec3 c)
{
    return hdr() || scene.range.z < .5 ? c : linearToDisplay(c);
}

vec3 encode(vec3 c)
{
    c = max(c,vec3(0));
    if (hdr() || scene.range.z < .5) return c;
    return mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),greaterThan(c,vec3(.04045)));
}

const vec3 waterColor = vec3(.090195,.115685,.12745);

struct Fog { float scale; vec3 offset; };

Fog computeFog(vec3 eye, bool surface, vec2 screen)
{
    float distanceToEye = atmosphere.fogMode.x > 0 ? length(eye) : abs(eye.z);
    float submerged = 0;
    if (!surface && atmosphere.viewport.z > 0 && atmosphere.viewport.w == 0 && atmosphere.waterPlane.w >= 0)
    {
        float dz = dot(eye,atmosphere.waterPlane.xyz);
        float height = dz + atmosphere.waterPlane.w;
        if (height < 0)
        {
            float depth = distanceToEye * clamp(height/dz,0,1);
            const float correction = .5*sqrt(1.25);
            submerged = clamp(.0625/(.5-correction-depth/2500)+.5+correction,0,1);
            distanceToEye -= depth;
        }
    }
    // The engine selects the underwater range and colour when the eye is submerged.
    float start = scene.range.x, end = scene.range.y;
    float amount = step(start,distanceToEye);
    if (atmosphere.fogMode.y > 0 && end > .5*start)
        amount = 1-exp(-2*max(0,distanceToEye-.5*start)/(end-.5*start));
    else if (end != start)
        amount = clamp((distanceToEye-start)/(end-start),0,1);
    // Authored visibility ramps were tuned for display-space blending.
    // Keep a small linear component for early haze over darker terrain.
    if (hdr()) amount *= .2+.8*amount;
    vec3 haze = sceneColor(scene.fog.rgb);
    if (atmosphere.air.x > 0 || atmosphere.air.y > 0)
    {
        vec3 path = mat3(atmosphere.toMain)*eye;
        float dz = dot(path,atmosphere.waterPlane.xyz);
        float span = max(1,abs(end));
        // Integrate exponential density along the ray, using its horizontal
        // limit near zero slope. The authored far visibility remains opaque.
        float h0 = clamp(8*atmosphere.air.z/span,-1,12);
        float h1 = clamp(8*(atmosphere.air.z+dz)/span,-1,12);
        float delta = h1-h0;
        float density = abs(delta)<.001 ? exp(-h0) : (exp(-h0)-exp(-h1))/delta;
        float opticalDepth = atmosphere.air.y*density*distanceToEye/span;
        amount += (1-amount)*(1-exp(-opticalDepth))*.38;
        vec3 ray = path*inversesqrt(max(dot(path,path),1e-8));
        haze = airLight(haze,sceneColor(scene.sun.rgb),dot(ray,atmosphere.visibleSun.xyz),
            dot(ray,atmosphere.waterPlane.xyz),atmosphere.visibleSun.w,atmosphere.air.x);
    }
    if (atmosphere.air.w > 0)
    {
        vec3 direction = mat3(atmosphere.toMain)*normalize(eye);
        haze = scatterAir(haze,sceneColor(scene.sun.rgb),dot(direction,atmosphere.visibleSun.xyz),
            dot(direction,atmosphere.waterPlane.xyz),atmosphere.visibleSun.w,atmosphere.air.w);
    }
    if (atmosphere.cycle.x+atmosphere.cycle.z > 0)
    {
        vec3 ray = mat3(atmosphere.toMain)*normalize(eye);
        haze = horizonColor(haze,dot(ray,atmosphere.visibleSun.xyz),dot(ray,atmosphere.waterPlane.xyz),atmosphere.cycle);
    }
    Fog fog = Fog((1-amount)*(1-submerged),
        haze*amount + sceneColor(waterColor*length(scene.ambient.rgb))*submerged*(1-amount));
    if (atmosphere.visibleSun.w > 0 && amount > 0)
    {
        vec3 ray = mat3(atmosphere.toMain)*normalize(eye);
        float phase = sunPhase(dot(ray,atmosphere.visibleSun.xyz));
        fog.offset += directLight()*(atmosphere.visibleSun.w*phase*amount);
    }
    float farPlane = atmosphere.fogMode.z, blend = atmosphere.fogMode.w;
    if (blend >= 0 && distanceToEye > blend)
    {
        float fade = clamp((farPlane-distanceToEye)/max(.0001,farPlane-blend),0,1);
        fog.scale *= fade*fade;
        fog.offset = mix(readTarget(textureLod(skyColor,screen,0).rgb),fog.offset,fade*fade);
    }
    return fog;
}

vec3 fogged(vec3 color, vec3 eye, bool additive)
{
    Fog fog = computeFog(eye,false,gl_FragCoord.xy*atmosphere.viewport.xy);
    return encode(color*fog.scale + (additive ? vec3(0) : fog.offset));
}

// Only sorted transparent draws are split. Keep the far side in the refraction
// source, and blend the near side against the finished surface and its depth.
bool skipTransparent(vec3 eye)
{
    if (atmosphere.lighting.y == 0) return false;
    float height = dot(atmosphere.waterPlane,vec4(eye,1));
    bool nearSide = (height >= 0) == (atmosphere.waterPlane.w >= 0);
    return nearSide != (atmosphere.lighting.y > 0);
}

// Blend bilinear weights with a cubic B-spline. Keep a normalized kernel as
// the sun moves across the texel grid, without sampling float depth linearly.
vec4 shadowWeights(float f, float softness)
{
    float g = 1-f;
    vec4 cubic = vec4(g*g*g,4-6*f*f+3*f*f*f,4-6*g*g+3*g*g*g,f*f*f)/6;
    return mix(vec4(0,g,f,0),cubic,softness);
}

// One depth gather per 2x2 block. Each tap receives its own plane correction.
float shadowBlock(vec3 coord, vec2 slope, float depth, vec2 wx, vec2 wy)
{
    vec4 blockers = textureGather(shadowDepth,coord).wzxy;
    vec4 receiver = depth+vec4(0,slope.x,slope.y,slope.x+slope.y);
    return dot(step(blockers,receiver),wx.xyxy*wy.xxyy);
}

float cloudTransmission(vec3 position)
{
    if (atmosphere.cloudShadow.x == 0) return 1;
    mat3 toWorld = mat3(atmosphere.worldAxis[0].xyz,atmosphere.worldAxis[1].xyz,atmosphere.worldAxis[2].xyz);
    vec3 sun = toWorld*atmosphere.visibleSun.xyz;
    float dz = atmosphere.cloudShadow.y+1900-dot(position,atmosphere.waterPlane.xyz);
    if (sun.z < .015 || dz <= 0) return 1;
    vec3 path = toWorld*position+sun*(dz/sun.z);
    float cover = textureLod(cloudSky,cloudUV(normalize(path)),0).a;
    return 1-atmosphere.cloudShadow.x*cover*smoothstep(.015,.2,sun.z);
}

float geometryVisibility(vec3 position, vec3 normal, vec3 planeNormal)
{
    int count = int(atmosphere.shadows.x);
    if (count == 0) return 1;
    float limit = atmosphere.shadows.y;
    float distanceToEye = abs(position.z);
    if (limit > 0 && distanceToEye >= limit) return 1;
    vec3 receiver = position + normal*atmosphere.shadows.w;
    // Blend adjacent scales across the outer 5% of a layer. Sampling
    // only the finer layer in its interior keeps the common case cheap.
    float light = 0, remaining = 1;
    for (int layer=0; layer<count; ++layer)
    {
        vec3 p = (atmosphere.lightClip[layer]*vec4(receiver,1)).xyz;
        vec2 uv = p.xy*.5+.5;
        vec2 margin = min(uv,1-uv);
        if (min(margin.x,margin.y) <= 0 || p.z<=0 || p.z>=1) continue;
        vec2 size = textureSize(shadowDepth,0).xy;
        vec2 pixel = uv*size-.5;
        vec2 f = fract(pixel);
        vec2 st = (floor(pixel)+1)/size;
        // Each comparison samples a different point on the receiving triangle.
        // Project its plane into the orthographic cascade. A single centre depth
        // makes the four comparisons disagree on steep sun-facing slopes.
        vec2 slope = vec2(0);
        if (any(notEqual(planeNormal,vec3(0))))
        {
            mat3 axes = transpose(mat3(atmosphere.lightClip[layer]));
            vec3 plane = (planeNormal * axes) / vec3(dot(axes[0],axes[0]),
                dot(axes[1],axes[1]),dot(axes[2],axes[2]));
            if (abs(plane.z) > 1e-5)
                slope = -2 * plane.xy / (plane.z * size);
        }
        float value;
        float softness = atmosphere.lighting.w;
        float origin = p.z-dot(slope,f);
        if (softness > 0)
        {
            if (atmosphere.materialLight.w > 0)
            {
                // Estimate blocker separation in shadow texels. Remove the
                // receiver slope before measuring it to keep terrain stable.
                vec4 blockers = textureGather(shadowDepth,vec3(st,layer)).wzxy;
                vec4 gap = blockers-(origin+vec4(0,slope.x,slope.y,slope.x+slope.y));
                vec4 occupied = step(vec4(1e-6),gap);
                float separation = dot(max(gap,vec4(0)),occupied)/max(1,dot(occupied,vec4(1)));
                mat3 axes = transpose(mat3(atmosphere.lightClip[layer]));
                float scale = size.x*length(axes[0])/max(1e-7,length(axes[2]));
                float penumbra = smoothstep(0,12,separation*scale);
                softness = mix(softness,mix(.2*softness,1,penumbra),atmosphere.materialLight.w);
            }
            vec4 wx = shadowWeights(f.x,softness), wy = shadowWeights(f.y,softness);
            vec2 texel = 1/size;
            value = shadowBlock(vec3(st-texel,layer),slope,origin-slope.x-slope.y,wx.xy,wy.xy)
                + shadowBlock(vec3(st+texel*vec2(1,-1),layer),slope,origin+slope.x-slope.y,wx.zw,wy.xy)
                + shadowBlock(vec3(st+texel*vec2(-1,1),layer),slope,origin-slope.x+slope.y,wx.xy,wy.zw)
                + shadowBlock(vec3(st+texel,layer),slope,origin+slope.x+slope.y,wx.zw,wy.zw);
        }
        else
            value = shadowBlock(vec3(st,layer),slope,origin,vec2(1-f.x,f.x),vec2(1-f.y,f.y));
        float weight = layer == count-1 ? 1 : smoothstep(0,.05,min(margin.x,margin.y));
        light += remaining*weight*value;
        remaining *= 1-weight;
        if (remaining == 0) break;
    }
    light += remaining;
    if (limit <= 0) return light;
    return mix(light,1,clamp((distanceToEye-atmosphere.shadows.z)/max(.0001,limit-atmosphere.shadows.z),0,1));
}

float visibility(vec3 position, vec3 normal, vec3 planeNormal)
{
    return cloudTransmission(position)*geometryVisibility(position,normal,planeNormal);
}

float visibility(vec3 position, vec3 normal)
{
    return visibility(position,normal,vec3(0));
}
