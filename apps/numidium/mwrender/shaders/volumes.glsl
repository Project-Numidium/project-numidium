// The volume is a tiled grid in eye space with quadratic depth slices.
// Shadow maps store reverse depth. A single lookup per cell is sufficient
// because the reconstruction filters over both the grid and scene history.
vec3 eyeRay(vec2 coord)
{
    return vec3((coord*2-1+fx.offset.xy)/fx.projection.xy,-1);
}

float sunlightAt(vec3 point)
{
    float transmission = cloudTransmission(point);
    if (atmosphere.shadows.y > 0 && -point.z > atmosphere.shadows.y) return transmission;
    for (int i=0; i<int(atmosphere.shadows.x); ++i)
    {
        vec3 p = (atmosphere.lightClip[i]*vec4(point,1)).xyz;
        if (max(abs(p.x),abs(p.y)) >= 1 || p.z <= 0 || p.z >= 1) continue;
        vec4 blockers = textureGather(shadowDepth,vec3(p.xy*.5+.5,i));
        float lit = dot(step(blockers,vec4(p.z+.00004)),vec4(.25));
        if (atmosphere.shadows.y > atmosphere.shadows.z)
            lit = mix(lit,1,smoothstep(atmosphere.shadows.z,atmosphere.shadows.y,-point.z));
        return transmission*lit;
    }
    return transmission;
}

// Average silhouette coverage once per column in the unused blue channel
// of the first slice. A depth sample on a twig otherwise casts a full shadow
// down every shaft that crosses it. Keep this mask in raster coordinates.
float ridgeCoverage(vec2 coord, vec2 pitch)
{
    float covered = 0;
    for (int y=0; y<4; ++y)
        for (int x=0; x<4; ++x)
        {
            vec2 p = coord + (vec2(x,y)-1.5)*.25*pitch;
            covered += dot(sign(textureGather(worldDepth,p)),vec4(1./64.));
        }
    return covered;
}

vec4 fillFroxel()
{
    if (fx.volume.z == 0) return vec4(0);
    vec2 tile = uv*vec2(4,fx.volume.z);
    float index = floor(tile.y)*4+floor(tile.x);
    // Keep the volume on stable rays and slice midpoints. Raster jitter
    // must not move all shadow lookups through the scene in lockstep.
    float fraction = (index+.5)/(4*fx.volume.z);
    vec3 point = eyeRay(fract(tile)+fx.jitter.xy)*atmosphere.fogMode.z*fraction*fraction;
    float height = atmosphere.air.z+dot(point,atmosphere.waterPlane.xyz);
    float density = exp(-clamp(height/3500.,-.4,6.));
    bool shafts = fx.volume.y > 0 && fx.sun.w > 0;
    float lit = shafts ? sunlightAt(point) : 0;
    vec2 pitch = fwidth(tile);
    float coverage = 0;
    if (index == 0 && shafts && atmosphere.response.y*fx.cycle.x > 0 && atmosphere.visibleSun.z < -.05)
        coverage = ridgeCoverage(tile,pitch);
    return vec4(density,lit*density,coverage,1);
}

// Resolve narrow gaps between distant silhouettes beyond the shadow cascades.
// Sample the solar path in the reduced-resolution pass, never the full-size resolve.
float ridgeTransmission(vec3 ray, vec2 tiles, vec2 margin)
{
    vec3 sun = atmosphere.visibleSun.xyz;
    float strength = atmosphere.response.y*fx.cycle.x;
    if (strength <= 0 || fx.volume.y <= 0 || fx.sun.w <= 0 || sun.z >= -.05) return 1;
    float focus = smoothstep(.67,.98,dot(normalize(ray),sun));
    if (focus <= 0) return 1;
    vec2 center = .5*(1+fx.projection.xy*sun.xy/-sun.z-fx.offset.xy);
    vec2 span = center-uv;
    // Bias the samples toward the disc. A narrow peak near the sun casts
    // a long shadow through the air even if most of the sky ray is clear.
    // Follow the filtered mask at roughly one tap per cell, with a bounded
    // cost for long rays. Sparse point taps repeat entire displaced outlines.
    float cells = length(span/(2*margin));
    int count = int(clamp(ceil(cells*1.25),8.,12.+6.*fx.volume.z));
    float blocked = 0;
    float weight = 0;
    for (int i=0; i<count; ++i)
    {
        float u = (i+.5)/count;
        float t = u*(1.8-.8*u);
        vec2 p = uv+span*t;
        if (any(greaterThan(abs(p-.5),vec2(.5)))) break;
        vec2 st = clamp(p,margin,1-margin)/tiles;
        blocked += textureLod(medium,st,0).b*t;
        weight += t;
    }
    float shadow = smoothstep(.02,.64,blocked/max(.001,weight));
    return 1-strength*focus*shadow;
}

vec4 integrateVolume()
{
    if (fx.volume.z == 0) return vec4(0);
    vec3 ray = eyeRay(uv);
    float end = min(atmosphere.fogMode.z,distanceAt(textureLod(worldDepth,uv,0).r));
    if (fx.enabled.x > 0)
    {
        float dz = dot(ray,atmosphere.waterPlane.xyz);
        if (dz < -1e-6) end = min(end,max(0,-atmosphere.waterPlane.w/dz));
    }
    float fraction = end/atmosphere.fogMode.z;
    vec2 tiles = vec2(4,fx.volume.z);
    vec2 margin = .5*tiles/textureSize(medium,0);
    vec2 coord = clamp(uv-fx.jitter.xy,margin,1-margin);
    vec2 total = vec2(0);
    float begin = 0;
    int slices = int(fx.volume.z)*4;
    for (int i=0; i<slices; ++i)
    {
        float t = float(i+1)/slices;
        float next = min(fraction,t*t);
        vec2 st = (vec2(i%4,i/4)+coord)/tiles;
        total += textureLod(medium,st,0).rg*(next-begin);
        if (next >= fraction) break;
        begin = next;
    }
    float transmission = ridgeTransmission(ray,tiles,margin);
    total.y *= transmission;
    return vec4(total/max(fraction,.00001),fraction,transmission);
}

vec3 applyVolume(vec3 color, float depth)
{
    // Reconstruct light at the exact surface. Depth weights keep a bright
    // sky sample from illuminating geometry in front of it.
    vec2 size = textureSize(medium,0);
    float range = min(1,distanceAt(depth)/atmosphere.fogMode.z);
    vec2 p = uv*size-.5;
    vec2 f = fract(p);
    vec4 sum = vec4(0);
    for (int i=0; i<4; ++i)
    {
        vec2 offset = vec2(i%2,i/2);
        vec4 value = textureLod(medium,(floor(p)+offset+.5)/size,0);
        vec2 linear = mix(1-f,f,offset);
        float delta = (range-value.b)/(.01+.2*range);
        float weight = linear.x*linear.y/(1+delta*delta);
        sum += vec4(value.rga,1)*weight;
    }
    vec3 average = sum.xyz/max(sum.w,.000001);
    vec3 ray = eyeRay(uv);
    float path = range*length(ray);
    // Existing material fog already reaches the authored horizon colour.
    // Limit extra attenuation to the middle distance and preserve dark foregrounds.
    float extinction = (1-exp(-path*average.x*fx.volume.x*.19))*(1-.7*range);
    vec3 direction = normalize(ray);
    float mu = dot(direction,atmosphere.visibleSun.xyz);
    float direct = (1-exp(-path*average.y*1.6))*fx.volume.y*fx.sun.w;
    float phase = sunPhase(mu);
    float contrast = atmosphere.response.y*(.23+fx.cycle.x);
    float fraction = clamp(average.y/max(average.x,.0001),0,1);
    direct *= mix(1,1.65*smoothstep(0,.85,fraction),min(1,contrast));
    vec3 glow = directLight()*direct*(.019+.31*phase+contrast*(.025*max(mu,0)+.66*phase));
    vec3 haze = horizonColor(sceneColor(scene.fog.rgb),mu,dot(direction,atmosphere.waterPlane.xyz),fx.cycle);
    // Retain localized light while attenuating the broad forward halo in
    // occluded air. Never darken the foreground, or a disabled shaft pass.
    float shadow = (1-average.z)*smoothstep(0,.16,path)*fx.volume.y*fx.sun.w;
    vec3 halo = directLight()*phase;
    vec3 shade = min(color*.34,halo)*shadow;
    return mix(color-shade,haze,extinction)+glow;
}

// Estimate scene exposure and solar visibility once per frame on the GPU.
// The sampled image precedes user effects, bloom, hands and overlays.
vec4 measureLight()
{
    float logLight = 0;
    if (fx.lens.z > 0)
    {
        for (int y=0; y<8; ++y)
            for (int x=0; x<12; ++x)
            {
                vec2 st = (vec2(x,y)+.5)/vec2(12,8);
                float light = dot(textureLod(worldColor,st,0).rgb,luma);
                logLight += log2(clamp(light,.003,1.5));
            }
    }
    float scale = clamp(.08/exp2(logLight/96),.55,atmosphere.response.w);
    float visible = 0;
    vec3 sun = atmosphere.visibleSun.xyz;
    if (sun.z < -.001 && fx.sun.w > 0)
    {
        vec2 center = .5*(1+fx.projection.xy*sun.xy/-sun.z-fx.offset.xy)-fx.jitter.xy;
        for (int i=0; i<24; ++i)
        {
            float angle = 2.39996*i;
            vec2 offset = vec2(cos(angle),sin(angle))*sqrt((i+.5)/24.)*.013;
            vec2 st = center+abs(fx.projection.xy)*offset;
            if (any(greaterThan(abs(st-.5),vec2(.5)))) continue;
            float depth = textureLod(worldDepth,st,0).r;
            float light = dot(textureLod(worldColor,st,0).rgb,luma);
            if (depth == 0) visible += smoothstep(.16,.9,light)/24.;
        }
        visible *= fx.sun.w;
    }
    if (fx.volume.w > 0)
    {
        vec2 previous = texelFetch(meter,ivec2(0),0).rg;
        scale = mix(scale,previous.x,exp(-fx.lens.w*(scale < previous.x ? 3.4 : 1.35)));
        visible = mix(visible,previous.y,exp(-fx.lens.w*23));
    }
    return vec4(scale,visible,0,1);
}

vec3 cameraResponse(vec3 color)
{
    vec2 response = texelFetch(meter,ivec2(0),0).rg;
    vec3 sun = atmosphere.visibleSun.xyz;
    if (response.y > .0001 && sun.z < -.001)
    {
        vec2 point = (uv*2-1+fx.offset.xy+2*fx.jitter.xy)/fx.projection.xy;
        vec2 center = sun.xy/-sun.z;
        vec2 d = point-center;
        float glare = .32/(1+85*dot(d,d))+.045*exp(-18*abs(d.y)-3*abs(d.x));
        vec2 ghost = point+.42*center;
        float ring = length(point+.8*center)-.09;
        vec3 flare = vec3(.35,.7,1)*exp(-180*dot(ghost,ghost))
            +vec3(1,.65,.42)*exp(-4800*ring*ring)*.38;
        color += response.y*directLight()*(glare*fx.lens.x+.22*flare*fx.lens.y);
    }
    return color*mix(1,response.x,fx.lens.z);
}
