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
    vec4 lighting; // clamp, transparent water pass (-1 behind, +1 in front), unused, unused
} atmosphere;
layout(set=0,binding=1) uniform sampler2DArray shadowDepth;
layout(set=0,binding=2) uniform sampler2D skyColor;

vec3 clampLighting(vec3 color)
{
    return atmosphere.lighting.x > 0 ? clamp(color,0,1) : max(color,vec3(0));
}

vec3 toDisplay(vec3 c)
{
    if (scene.range.z < .5) return c;
    return mix(c*12.92,1.055*pow(max(c,vec3(0)),vec3(1.0/2.4))-.055,greaterThan(c,vec3(.0031308)));
}

vec3 encode(vec3 c)
{
    c = max(c,vec3(0));
    if (scene.range.z < .5) return c;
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
    Fog fog = Fog((1-amount)*(1-submerged),
        scene.fog.rgb*amount + waterColor*length(scene.ambient.rgb)*submerged*(1-amount));
    float farPlane = atmosphere.fogMode.z, blend = atmosphere.fogMode.w;
    if (blend >= 0 && distanceToEye > blend)
    {
        float fade = clamp((farPlane-distanceToEye)/max(.0001,farPlane-blend),0,1);
        fog.scale *= fade*fade;
        fog.offset = mix(toDisplay(textureLod(skyColor,screen,0).rgb),fog.offset,fade*fade);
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

// Bilinear percentage-closer filtering. Compare before interpolation, including
// on hardware where a float depth format only supports nearest sampling.
float visibility(vec3 position, vec3 normal, vec3 planeNormal)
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
        vec2 st = (floor(pixel)+.5)/size;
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
        float value = 0;
        for (int y=0; y<=1; ++y)
            for (int x=0; x<=1; ++x)
            {
                vec2 w = mix(1-f,f,vec2(x,y));
                float blocker = textureLod(shadowDepth,vec3(st+vec2(x,y)/size,layer),0).r;
                float tapDepth = p.z + dot(slope,vec2(x,y)-f);
                value += w.x*w.y*step(blocker,tapDepth);
            }
        float weight = layer == count-1 ? 1 : smoothstep(0,.05,min(margin.x,margin.y));
        light += remaining*weight*value;
        remaining *= 1-weight;
        if (remaining == 0) break;
    }
    light += remaining;
    if (limit <= 0) return light;
    return mix(light,1,clamp((distanceToEye-atmosphere.shadows.z)/max(.0001,limit-atmosphere.shadows.z),0,1));
}

float visibility(vec3 position, vec3 normal)
{
    return visibility(position,normal,vec3(0));
}
