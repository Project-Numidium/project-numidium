// A separate, near-field grid keeps the small footprint of lamps independent
// of the terrain draw distance. RGB is linear in-scattering, A is extinction.
// The same binding holds its depth-integrated result during reconstruction.
layout(set=1,binding=16) uniform sampler2D scatterMap;
layout(set=1,binding=17) uniform sampler3D mistNoise;

float scatterPhase(float cosine)
{
    float g = .76*fx.scatter.z;
    float d = max(.04,1+g*g-2*g*cosine);
    return min(6.,(1-g*g)/(d*sqrt(d)));
}

// Trace toward the emitter in the opaque depth buffer. A finite thickness
// prevents a foreground railing casting a solid shadow across the whole room.
// A source behind an opening still lights samples visible through that opening.
float volumeVisibility(vec3 point, vec3 delta, bool openings)
{
    if (fx.scatter.y <= 0) return 1;
    float blocked = 0;
    float aperture = 0;
    int count = int(fx.media.x)+1;
    float reach = length(delta);
    for (int i=0; i<count; ++i)
    {
        vec3 p = point+delta*((i+.65)/count);
        if (p.z >= -1) break;
        vec2 st = projectEye(p);
        if (any(greaterThan(abs(st-.5),vec2(.5)))) break;
        float gap = -p.z-distanceAt(textureLod(worldDepth,st,0).r);
        float bias = max(1.,-p.z*.002);
        float thickness = max(12.,reach*.32);
        float hit = smoothstep(bias,2*bias,gap)*(1-smoothstep(thickness,2*thickness,gap));
        // In an interior an authored daylight source can sit behind a
        // luminous window mesh. Test the first depth crossing for transmission
        // through the bright parts of that mesh, retaining opaque mullions.
        if (openings && gap > bias && blocked < .1)
        {
            float t = clamp(gap/max(.001,-delta.z),0.,1./count);
            vec2 entry = projectEye(p-t*delta);
            vec3 radiance = textureLod(worldColor,entry,0).rgb;
            aperture = smoothstep(.65,1.6,dot(radiance,vec3(.2126,.7152,.0722)))*screenWeight(entry);
        }
        blocked = max(blocked,hit*screenWeight(st));
    }
    return 1+fx.scatter.y*(aperture*blocked*3.-blocked);
}

// Smooth, world-anchored variation. Move with the simulated weather, never
// the camera or the frame counter.
float mistPattern(vec2 p)
{
    vec2 a = sin(p+sin(p.yx*.73));
    return .56+.24*a.x+.20*a.y;
}

// Mean density of an exponential layer between two heights, in scale
// heights. The horizontal limit is finite. The final segment can be much
// shorter than a grid slice when it ends on the surface of the river.
float layerMean(float a, float b)
{
    float span = abs(a-b);
    return span < .001 ? exp(-.5*(a+b)) : abs(exp(-a)-exp(-b))/span;
}

// Advect a 3D density field through a stationary envelope above the water.
// Broad, slow banks feed rising filaments. Distort their edges as they lift
// and soften the density threshold to disperse them near the top.
float vapour(vec3 world, float ceiling)
{
    float h = clamp((world.z-env.water.x)/ceiling,0.,1.);
    float spread = h*fx.wisps.z;
    vec3 p = (world-fx.mistOffset.xyz)/vec3(135,135,115);
    float bank = textureLod(mistNoise,vec3(p.xy*.46,p.z*.29)/64.,0).r;
    vec2 bend = vec2(textureLod(mistNoise,(p*1.55+7.)/64.,0).r,
                     textureLod(mistNoise,(p*1.55-13.)/64.,0).r)-.5;
    p.xy += bend*((.38+1.8*spread)*fx.wisps.y);
    float body = textureLod(mistNoise,p/64.,0).r;
    float detail = textureLod(mistNoise,(p*2.8+23.)/64.,0).r;
    float field = mix(body,bank,.36)+fx.wisps.y*.32*(detail-.5);
    float edge = .89-.69*fx.wisps.w+.14*spread;
    float softness = .065+.19*spread;
    float plume = smoothstep(edge-softness,edge+softness,field);
    return plume*(1-smoothstep(.18,1.,h))*(1-.85*spread);
}

float waterMist(vec3 ray, float begin, float end, float slope, float sliceDepth)
{
    vec2 heights = max(vec2(0),atmosphere.waterPlane.w+slope*vec2(begin,end));
    float layer = layerMean(heights.x/68.,heights.y/68.);
    if (layer < .0001) return 0;
    vec3 stepWorld = mat3(fx.inverseView)*ray;
    vec3 origin = fx.inverseView[3].xyz;
    vec2 p = origin.xy+stepWorld.xy*(.5*(begin+end))-fx.mistOffset.xy;
    float base = layer*(.7*mistPattern(p/240.)+.3*mistPattern(p/87.));
    float strength = smoothstep(0,.35,fx.wisps.x)*smoothstep(0,.28,fx.wisps.w);
    base *= 1-.53*strength;
    float ceiling = 52.+285.*fx.wisps.x;
    if (strength == 0 || min(heights.x,heights.y) >= ceiling) return base;

    // Clip the march to the plume layer. Base the sample budget on the
    // complete slice so clipping against moving geometry never changes it.
    float lo = begin, hi = end;
    if (slope < -1e-6) lo = max(lo,(ceiling-atmosphere.waterPlane.w)/slope);
    if (slope > 1e-6) hi = min(hi,(ceiling-atmosphere.waterPlane.w)/slope);
    int count = int(clamp(ceil(sliceDepth/84.),1.,fx.media.x));
    float sum = 0;
    for (int j=0; j<count; ++j)
    {
        float t = mix(lo,hi,(j+.5)/count);
        sum += vapour(origin+stepWorld*t,ceiling);
    }
    float plume = sum*(hi-lo)/(count*max(.0001,end-begin));
    return base+.54*strength*plume;
}

vec3 scatteredLights(vec3 point, vec3 ray, float segment)
{
    vec3 result = vec3(0);
    if (fx.scatter.x <= 0 || scene.directionCount.w == 0) return result;
    LightList list = lightsAt(point);
    int budget = int(fx.media.x)-1;
    for (int i=nextLight(list); i<int(scene.directionCount.w); i=nextLight(list))
    {
        vec4 light = scene.lights[i*2];
        vec3 delta = light.xyz-point;
        // Evaluate small lights at closest approach inside the slice. Limit
        // their path length so a thin lantern cannot light an entire far slice.
        float center = dot(ray,delta);
        float along = clamp(center,-.5*segment,.5*segment);
        vec3 offset = delta-ray*along;
        float d2 = dot(offset,offset)/(light.w*light.w);
        if (d2 >= 1) continue;
        vec3 power = sceneColor(max(vec3(0),scene.lights[i*2+1].rgb));
        if (dot(power,power) <= 0) continue;
        float mu = dot(ray,offset)*inversesqrt(max(1.,dot(offset,offset)));
        float phase = mix(1.,scatterPhase(mu),.55);
        // Integrate a finite core along this part of the view ray. Evaluating
        // only at the slice centre makes a small moving lamp pulse at slice
        // boundaries. The analytic integral keeps a nearby lamp localized.
        vec3 perpendicular = delta-center*ray;
        float core = .0049+dot(perpendicular,perpendicular)/(light.w*light.w);
        vec2 bounds = (vec2(-.5,.5)*segment-center)/light.w;
        vec2 integral = bounds*inversesqrt(core+bounds*bounds);
        if (scene.lights[2*i+1].w > 0)
        {
            // Sample at equal fractions of the integrated energy. Even a long
            // depth slice then resolves the cone close to a small emitter.
            float cone = 0;
            for (int j=0; j<4; ++j)
            {
                float u = mix(integral.x,integral.y,(j+.5)*.25);
                float t = center + light.w*u*sqrt(core/max(1e-6,1.-u*u));
                vec3 toLight = delta-ray*t;
                cone += spotFactor(i,point+ray*t,toLight/max(.0001,length(toLight)));
            }
            if (cone <= 0) continue;
            power *= .25*cone;
        }
        float falloff = (integral.y-integral.x)*(1-d2)*(1-d2)/(core*max(segment,.001));
        float shadow = volumeVisibility(point+ray*along,offset,fx.scatter.w > 0 && center > 0);
        result += power*(phase*shadow*falloff);
        if (--budget == 0) break;
    }
    return result*(.00033*fx.scatter.x);
}

vec3 submergedLight(vec3 point, vec3 world, vec3 ray)
{
    vec3 up = atmosphere.waterPlane.xyz;
    vec3 sun = scene.directionCount.xyz;
    float elevation = dot(up,sun);
    if (fx.mist.w <= 0 || elevation <= .01 || env.sunSpecular.a <= 0) return vec3(0);
    vec3 source = -refract(-sun,up,1./1.333);
    float distance = max(0,env.water.x-world.z)/max(.1,dot(source,up));
    vec2 hit = world.xy+(mat3(fx.inverseView)*source).xy*distance;
    // Trace each column to the refracting surface. Neighbouring columns
    // focus and disperse sunlight as the wave pattern travels over them.
    vec2 p = hit/49.;
    vec2 wave = sin(p+sin(p.yx*1.57+env.water.y*.45)+env.water.y*vec2(.23,-.31));
    float focus = smoothstep(.28,.96,abs(wave.x*wave.y));
    float lit = sunlightAt(point)*fx.mist.w*smoothstep(.01,.18,elevation)*clamp(env.sunSpecular.a/.12,0,1);
    return directLight()*vec3(.24,.78,1)*exp(-distance*vec3(.007,.003,.002))*
        (lit*(.00009+.00072*focus)*scatterPhase(dot(ray,source)));
}

float terrainHeight(ivec2 cell)
{
    int index = cell.y*int(fx.groundGrid.w)+cell.x;
    return fx.heights[index/4][index%4];
}

// Scene depth contains actors, steps and walls. Use only terrain for the
// density field, and let the sightline depth clip it during integration.
float groundMist(vec3 world)
{
    vec2 p = (world.xy-fx.groundGrid.xy)*fx.groundGrid.z;
    // Fade relative to the eye so scrolling the cache never moves the edge.
    float radius = length(world.xy-fx.inverseView[3].xy)*fx.groundGrid.z;
    if (radius >= 10) return 0;
    ivec2 i = ivec2(p);
    vec2 f = fract(p);
    float a = mix(terrainHeight(i),terrainHeight(i+ivec2(1,0)),f.x);
    float b = mix(terrainHeight(i+ivec2(0,1)),terrainHeight(i+ivec2(1,1)),f.x);
    float base = mix(a,b,f.y);
    float height = world.z-base;
    float land = fx.enabled.x > 0 ? smoothstep(-32,48,base-env.water.x) : 1;
    return fx.mist.x*land*(1-smoothstep(7,10,radius))*exp(-abs(height)/92.)
        *mistPattern((world.xy-fx.drift.xy*.18)/240.);
}

// A terrain layer can be much thinner than one local-light slice. Integrate
// only the visible interval, so a sample behind a hillside cannot light the
// air in front of it. Return mean density and its sunlit portion together.
vec2 groundLayer(vec3 ray, vec3 worldRay, float begin, float end, float sliceDepth)
{
    float horizontal = length(worldRay.xy)*fx.groundGrid.z;
    if (begin*horizontal >= 10.) return vec2(0);
    // Choose the sample count from the complete slice, independent of the
    // depth buffer. The last interval shrinks continuously at a surface.
    float cells = sliceDepth*fx.groundGrid.z;
    int count = int(clamp(ceil(cells*(fx.media.x+2.)),1.,12.));
    vec2 sum = vec2(0);
    for (int i=0; i<count; ++i)
    {
        float t = mix(begin,end,(i+.5)/count);
        float density = groundMist(fx.inverseView[3].xyz+worldRay*t);
        float lit = density > .0001 && fx.sun.w > 0 ? sunlightAt(ray*t) : 0;
        sum += vec2(density,density*lit);
    }
    return sum/count;
}

vec4 scatterGrid()
{
    vec2 tiles = vec2(4,fx.media.x);
    vec2 tile = uv*tiles;
    float index = dot(floor(tile),vec2(1,4));
    float stepSize = 1./(4*fx.media.x);
    float start = index*stepSize;
    float finish = start+stepSize;
    vec3 viewRay = eyeRay(fract(tile));
    float segment = (finish*finish-start*start)*fx.media.y*length(viewRay);
    vec3 ray = normalize(viewRay);
    vec3 point = viewRay*(fx.media.y*.5*(start*start+finish*finish));
    vec3 world = (fx.inverseView*vec4(point,1)).xyz;
    float indoor = fx.scatter.w;
    float density = indoor*.00019;
    vec3 light = scatteredLights(point,ray,segment)*(1+indoor);
    float mist=fx.mist.x>0 ? groundMist(world) : 0.;
    float medium=density+.00012*mist;
    if (room.anchor.w > 0 && room.response.w > 0 && medium > 0 && fx.media.z<=0)
        light += worldBounce(world,vec3(0),true)*(medium*room.response.w);
    // Only boost local emitters, leaving authored media and clear-air beams alone.
    if (fx.mist.x > 0 && any(greaterThan(light,vec3(0))))
        light *= 1+1.8*mist;
    if (fx.media.z > 0)
        light += submergedLight(point,world,ray);
    else
    {
        vec3 tint = sceneColor(scene.ambient.rgb)*.45+sceneColor(scene.fog.rgb)*.21;
        light += density*tint*mix(1.,.14,fx.cycle.z);
        if (fx.mist.z > 0 && atmosphere.moon.w > 0)
        {
            vec3 moon = atmosphere.moon.xyz;
            // Clear air carries only the narrow shaft.
            float alignment = dot(ray,moon);
            float beam = smoothstep(.68,.99,alignment);
            float visibility = beam > .02 ? volumeVisibility(point,moon*480.,false) : 1.;
            light += vec3(.000002,.000004,.000009)*(fx.mist.z*atmosphere.moon.w*visibility
                *scatterPhase(alignment)*(.012+.05*beam));
        }
    }

    // Optional world-space media authored by a game or mod. Coincident
    // endpoints create a soft sphere, separated endpoints a directed beam.
    for (int i=0; i<int(fx.media.w); ++i)
    {
        vec4 startPoint = fx.sources[3*i];
        vec4 axis = fx.sources[3*i+1];
        vec4 color = fx.sources[3*i+2];
        vec3 d = point-startPoint.xyz;
        float u = clamp(dot(d,axis.xyz),0,axis.w);
        float radius = length(d-u*axis.xyz)/startPoint.w;
        if (radius >= 1) continue;
        float amount = color.w*(1-smoothstep(.1,1.,radius));
        float lit = axis.w > 0 ? volumeVisibility(point,-d,false)*scatterPhase(-dot(ray,axis.xyz)) : 1.;
        light += color.rgb*(amount*lit*.001);
        density += amount*.0008;
    }
    // Coefficients per 1024 units retain precision in half-float attachments.
    return vec4(light,density)*1024.;
}

float scatterEnd(vec3 ray, float depth)
{
    float end = min(fx.media.y,distanceAt(depth));
    float vertical = dot(ray,atmosphere.waterPlane.xyz);
    if (fx.enabled.x > 0 && abs(vertical) > 1e-6)
    {
        float surface = -atmosphere.waterPlane.w/vertical;
        if (surface > 0) end = min(end,surface);
    }
    return end;
}

vec4 integrateScatter()
{
    vec3 ray = eyeRay(uv);
    float depth = textureLod(worldDepth,uv,0).r;
    float end = scatterEnd(ray,depth);
    vec3 up = atmosphere.waterPlane.xyz;
    float slope = dot(ray,up);
    float pathScale = length(ray);
    vec3 direction = ray/pathScale;
    vec3 worldRay = mat3(fx.inverseView)*ray;

    vec3 ambient = sceneColor(scene.ambient.rgb)*.45+sceneColor(scene.fog.rgb)*.21;
    vec3 groundTint = ambient*mix(1.,.14,fx.cycle.z);
    ambient = mix(ambient,ambient*.14+vec3(.045,.09,.17),fx.cycle.z);
    vec3 sun = directLight()*(.18*fx.sun.w*scatterPhase(dot(direction,atmosphere.visibleSun.xyz)));
    vec3 moon = vec3(.012,.024,.054)*(fx.mist.z*atmosphere.moon.w*scatterPhase(dot(direction,atmosphere.moon.xyz)));
    vec2 tiles = vec2(4,fx.media.x);
    vec2 margin = .5*tiles/textureSize(scatterMap,0);
    vec2 coord = clamp(uv,margin,1-margin);
    vec3 total = vec3(0);
    float transmittance = 1;
    float begin = 0;
    int count = int(4*fx.media.x);
    for (int i=0; i<count; ++i)
    {
        float f = float(i+1)/count;
        float sliceEnd = f*f*fx.media.y;
        float next = min(end,sliceEnd);
        vec2 st = (vec2(i%4,i/4)+coord)/tiles;
        float segment = (next-begin)*pathScale;
        vec4 value = textureLod(scatterMap,st,0)*(segment/1024.);
        if (fx.mist.x > 0)
        {
            vec2 layer = groundLayer(ray,worldRay,begin,next,sliceEnd-begin);
            value += vec4(groundTint*layer.x+sun*layer.y,layer.x)*(.00053*segment);
            if (layer.x > 0 && fx.mist.z > 0 && atmosphere.moon.w > 0)
            {
                vec3 point = ray*(.5*(begin+next));
                float lit = volumeVisibility(point,atmosphere.moon.xyz*480.,false);
                value.rgb += moon*(lit*layer.x*(3.5/6000.)*segment);
            }
        }
        float mist = 0;
        if (fx.mist.y > 0)
            mist = fx.mist.y*waterMist(ray,begin,next,slope,sliceEnd-begin);
        if (mist > .0001)
        {
            vec3 point = ray*(.5*(begin+next));
            vec3 tint = ambient;
            if (fx.sun.w > 0) tint += sun*sunlightAt(point);
            if (fx.mist.z > 0 && atmosphere.moon.w > 0)
                tint += moon*volumeVisibility(point,atmosphere.moon.xyz*480.,false);
            float amount = mist*.00093*segment;
            value.rgb *= 1+1.8*mist;
            value += vec4(tint,1)*amount;
        }
        float through = exp(-value.a);
        float average = value.a < .001 ? 1-.5*value.a : (1-through)/value.a;
        total += transmittance*value.rgb*average;
        transmittance *= through;
        if (next >= end) break;
        begin = next;
    }
    return vec4(total,transmittance);
}

vec3 applyScatter(vec3 color, float depth)
{
    vec2 size = textureSize(scatterMap,0);
    vec2 p = uv*size-.5;
    vec2 f = fract(p);
    float end = scatterEnd(eyeRay(uv),depth);
    vec4 sum = vec4(0);
    float weights = 0;
    for (int i=0; i<4; ++i)
    {
        vec2 offset = vec2(i%2,i/2);
        vec2 st = (floor(p)+offset+.5)/size;
        vec2 linear = mix(1-f,f,offset);
        float other = scatterEnd(eyeRay(st),textureLod(worldDepth,st,0).r);
        float delta = (end-other)/(4+.06*end);
        float weight = linear.x*linear.y/(1+delta*delta);
        sum += textureLod(scatterMap,st,0)*weight;
        weights += weight;
    }
    // No matching surface at a silhouette means no trustworthy estimate.
    sum /= max(weights,.000001);
    return mix(color,color*sum.a+sum.rgb,min(1.,weights*5.));
}
