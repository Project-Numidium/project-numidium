layout(set=1,binding=14) uniform sampler2D localProbe;
layout(set=1,binding=15) uniform sampler2D indirectLight;

vec2 foldOctahedron(vec2 p)
{
    return (1-abs(p.yx))*mix(vec2(-1),vec2(1),greaterThanEqual(p,vec2(0)));
}

vec2 projectEye(vec3 p)
{
    return .5*(1-fx.offset.xy+fx.projection.xy*p.xy/max(.0001,-p.z));
}

float screenWeight(vec2 coord)
{
    vec2 edge = min(coord,1-coord);
    return smoothstep(0,.065,min(edge.x,edge.y));
}

// One camera-local HDR radiance probe. Capture the visible cone in world
// directions, fading unseen texels to the authored ambient as the eye moves.
vec4 updateProbe()
{
    vec2 p = 2*uv-1;
    vec3 dir = vec3(p,1-dot(abs(p),vec2(1)));
    if (dir.z < 0) dir.xy = foldOctahedron(p);
    dir = normalize(dir);
    vec3 fallback = ambientLight(scene.ambient.rgb,mat3(fx.view)*dir);
    fallback += sceneColor(atmosphere.skyLight.rgb)*(.24*max(dir.z,0));
    vec3 old = fallback;
    if (fx.trace.y > 0)
    {
        float decay = exp(-fx.trace.z/180-fx.lens.w*.16);
        old = mix(fallback,textureLod(localProbe,uv,0).rgb,decay);
    }
    vec3 eye = mat3(fx.view)*dir;
    vec2 coord = projectEye(eye);
    float weight = screenWeight(coord);
    if (eye.z >= 0 || weight <= 0) return vec4(old,1);
    vec2 d = 3./textureSize(worldColor,0);
    vec3 light = vec3(0);
    for (int i=0; i<4; ++i)
    {
        vec2 offset = vec2(i&1,i>>1)*2-1;
        light += .25*clamp(textureLod(worldColor,coord+d*offset,0).rgb,vec3(0),vec3(3));
    }
    float rate = fx.trace.y == 0 ? 1 : 1-exp(-max(.001,fx.lens.w)*14);
    return vec4(mix(old,light,weight*rate),1);
}

vec3 probeAt(vec3 dir)
{
    dir = mat3(fx.inverseView)*dir;
    dir /= max(.0001,dot(abs(dir),vec3(1)));
    vec2 p = dir.z >= 0 ? dir.xy : foldOctahedron(dir.xy);
    return textureLod(localProbe,.5+.5*p,0).rgb;
}

vec3 irradiance(vec3 n)
{
    vec3 t = normalize(cross(n,abs(n.z) > .9 ? vec3(1,0,0) : vec3(0,0,1)));
    vec3 b = cross(n,t);
    vec3 light = 2*probeAt(n);
    for (int i=0; i<6; ++i)
    {
        float a = i*1.04719755;
        light += probeAt(n+1.3*(t*cos(a)+b*sin(a)));
    }
    return min(light*.125,vec3(.55));
}

// March in view space, refining the first front-to-back crossing. Only
// trust hits near the depth surface, away from the edge of the screen.
vec4 reflectionHit(vec3 start, vec3 ray, int quality)
{
    int steps = 6+6*quality;
    float previous = 0;
    float reach = clamp(-start.z*.92,140,980);
    for (int i=1; i<=steps; ++i)
    {
        float f = float(i)/steps;
        float t = reach*f*f + 2;
        vec3 p = start+t*ray;
        vec2 coord = projectEye(p);
        float confidence = screenWeight(coord);
        if (p.z > -1 || confidence <= 0) break;
        float dz = -p.z-distanceAt(textureLod(worldDepth,coord,0).r);
        if (dz >= 0)
        {
            if (dz > 8+.75*(t-previous)) break;
            for (int j=0; j<3; ++j)
            {
                float mid = .5*(t+previous);
                vec3 pt = start+ray*mid;
                if (-pt.z > distanceAt(textureLod(worldDepth,projectEye(pt),0).r)) t = mid;
                else previous = mid;
            }
            p = start+ray*t;
            coord = projectEye(p);
            float error = abs(-p.z-distanceAt(textureLod(worldDepth,coord,0).r));
            confidence *= (1-smoothstep(2,12,error))*(1-smoothstep(.72,1,f))*smoothstep(2,14,t);
            return vec4(min(textureLod(worldColor,coord,0).rgb,vec3(3)),confidence);
        }
        previous = t;
    }
    return vec4(0);
}

// Integrate scene radiance over fixed screen regions. Sampling a handful of
// full-resolution pixels at fixed offsets from each receiver stamps displaced
// copies of emissive textures onto nearby geometry.
vec4 areaEmitter()
{
    vec2 cell = vec2(dFdx(uv.x),dFdy(uv.y));
    vec3 flux = vec3(0);
    float energy = 0;
    float weightedDepth = 0;
    const int side = 8;
    for (int i=0; i<side*side; ++i)
    {
        vec2 offset = (vec2(i%side,i/side)+.5)/side-.5;
        vec2 p = uv+cell*offset;
        float depth = textureLod(worldDepth,p,0).r;
        if (depth <= 0) continue;
        float z = distanceAt(depth);
        if (z > 3160) continue;
        vec3 c = max(textureLod(worldColor,p,0).rgb,vec3(0));
        // Bound hot texels without clipping their hue. Empty and sky samples
        // retain their share of the footprint but contribute no light.
        c *= screenWeight(p)/(1+max(c.r,max(c.g,c.b))*.8);
        float weight = dot(c,vec3(.2126,.7152,.0722));
        flux += c;
        energy += weight;
        weightedDepth += z*weight;
    }
    return vec4(flux/(side*side),weightedDepth/max(energy,1e-6));
}

vec3 diffuseBounce(vec3 eye, vec3 normal, vec2 center, int quality)
{
    ivec2 size = textureSize(indirectLight,0);
    vec2 pos = center*size-.5;
    int radius = 1+quality;
    ivec2 base = ivec2(floor(pos));
    ivec2 lo = max(base+1-radius,ivec2(0));
    ivec2 hi = min(base+radius,size-1);
    vec3 light = vec3(0);
    for (int y=lo.y; y<=hi.y; ++y)
    for (int x=lo.x; x<=hi.x; ++x)
    {
        ivec2 index = ivec2(x,y);
        vec2 offset = (vec2(index)-pos)/radius;
        float kernel = max(0,1-dot(offset,offset));
        if (kernel <= 0) continue;
        vec4 source = texelFetch(indirectLight,index,0);
        if (source.a <= 0) continue;
        vec2 coord = (vec2(index)+.5)/size;
        vec3 point = vec3((2*coord-1+fx.offset.xy)/fx.projection.xy,-1)*source.a;
        vec3 delta = point-eye;
        float d2 = dot(delta,delta);
        float cosine = max((dot(normal,delta)-.15)*inversesqrt(max(.01,d2))-.05,0);
        light += source.rgb*(kernel*kernel*cosine*(1-smoothstep(900,25600,d2)));
    }
    // The squared radial kernel integrates to pi * radius^2 / 3.
    return light*(2.8*.95493/(radius*radius));
}

vec4 traceLighting()
{
    vec2 size = textureSize(worldDepth,0);
    vec2 center = (floor(uv*size)+.5)/size;
    float depth = textureLod(worldDepth,center,0).r;
    if (depth <= 0) return vec4(0);
    vec3 eye = eyeAt(center,depth);
    float fade = 1-smoothstep(1250,3000,-eye.z);
    if (fade <= 0) return vec4(0);
    vec3 n = depthNormal(center,size,eye);
    if (dot(n,n) < .5) return vec4(0);
    vec4 surface = textureLod(worldColor,center,0);
    vec3 light = vec3(0);
    int quality = int(fx.trace.x);
    float mask = clamp(1-surface.a,0,1);
    if (mask > .01 && fx.indirect.x+fx.indirect.y > 0)
    {
        vec3 ray = reflect(normalize(eye),n);
        vec4 hit = fx.indirect.x > 0 ? reflectionHit(eye+n*max(1,-eye.z*.002),ray,quality) : vec4(0);
        vec3 fallback = fx.indirect.y > 0 ? probeAt(ray)*fx.indirect.y : vec3(0);
        light = mask*mix(fallback,hit.rgb*fx.indirect.x,hit.a);
    }
    vec3 bounce = vec3(0);
    if (fx.indirect.z > 0) bounce += diffuseBounce(eye,n,center,quality)*fx.indirect.z;
    if (fx.indirect.w > 0) bounce += irradiance(n)*fx.indirect.w;
    // Estimate the receiving tint from the lit scene. Limit energy on
    // emissive pixels and avoid turning a black interior into a light source.
    light += bounce*min(vec3(.65),sqrt(max(vec3(0),surface.rgb)));
    return vec4(fade*light,-eye.z);
}

vec3 resolveLighting(float depth)
{
    float z = distanceAt(depth);
    if (z >= 3000) return vec3(0);
    vec2 size = textureSize(indirectLight,0);
    vec2 pos = uv*size-.5;
    vec2 base = floor(pos);
    vec4 sum = vec4(0);
    for (int i=0; i<4; ++i)
    {
        vec2 offset = vec2(i&1,i>>1);
        vec4 v = textureLod(indirectLight,(base+offset+.5)/size,0);
        vec2 w = 1-abs(fract(pos)-offset);
        float weight = w.x*w.y*(1-smoothstep(.006,.046,abs(z-v.w)/max(z,50)));
        sum += weight*vec4(v.rgb,1);
    }
    return sum.rgb/max(.18,sum.w);
}
