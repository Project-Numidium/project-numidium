#version 450
layout(location=0) in vec3 eyePosition;
layout(location=1) in vec3 eyeNormal;
layout(location=2) in vec4 tint;
layout(location=3) in vec2 texCoord;
layout(location=4) in vec2 glowCoord;
#ifndef DEPTH_ONLY
layout(location=0) out vec4 outColor;
#endif

struct PointLight { vec4 positionRadius; vec4 color; };
layout(binding=0) uniform Lighting
{
    vec4 ambient;
    vec4 sun;
    vec4 directionCount;
    vec4 fog;
    vec4 range;
    PointLight lights[128];
} scene;
layout(binding=1) uniform Material
{
    vec4 diffuse;
    vec4 ambient;
    vec4 emissive;
    vec4 specular;
    vec4 flags;
} material;
layout(binding=2) uniform sampler2D baseMap;
layout(binding=3) uniform sampler2D normalMap;
layout(binding=4) uniform sampler2D glowMap;

bool acceptAlpha(int mode, float a, float threshold)
{
    switch (mode) {
        case 1: return a < threshold;
        case 2: return a == threshold;
        case 3: return a <= threshold;
        case 4: return a > threshold;
        case 5: return a != threshold;
        case 6: return a >= threshold;
        case 7: return false;
    }
    return true;
}

void main()
{
#ifdef DEPTH_ONLY
    if (material.flags.x != 0.0)
    {
        float alpha = texture(baseMap, texCoord).a * material.diffuse.a * (int(material.flags.w) == 2 ? tint.a : 1.0);
        if (!acceptAlpha(int(material.flags.x), alpha, material.flags.y)) discard;
    }
#else
    vec4 base = texture(baseMap, texCoord);
    vec3 dx = dFdx(eyePosition), dy = dFdy(eyePosition);
    vec2 du = dFdx(texCoord), dv = dFdy(texCoord);
    vec3 n = length(eyeNormal) > 0.001 ? normalize(eyeNormal) : normalize(cross(dy,dx));
    if (!gl_FrontFacing) n = -n;
    vec4 bump = texture(normalMap, texCoord);
    if (material.flags.z > 0.5)
    {
        // Recover the tangent frame from the selected UV stream, including mirrored islands.
        vec3 x = cross(dy, n), y = cross(n, dx);
        vec3 t = x * du.x + y * dv.x;
        vec3 b = x * du.y + y * dv.y;
        float scale = max(dot(t,t), dot(b,b));
        if (scale > 1e-15)
        {
            vec3 m = bump.xyz * 2.0 - 1.0;
            n = normalize((m.x*t - m.y*b)*inversesqrt(scale) + m.z*n);
        }
    }
    int vertexMode = int(material.flags.w);
    float alpha = base.a * material.diffuse.a * (vertexMode == 2 ? tint.a : 1.0);
    if (!acceptAlpha(int(material.flags.x), alpha, material.flags.y)) discard;
    vec3 lighting = scene.sun.rgb * max(dot(n,scene.directionCount.xyz),0.0);
    vec3 spec = vec3(0);
    vec3 view = normalize(-eyePosition);
    for (int i=0; i<int(scene.directionCount.w); ++i)
    {
        vec4 pos = scene.lights[i].positionRadius;
        vec3 delta = pos.xyz - eyePosition;
        float dist = length(delta);
        if (dist >= pos.w) continue;
        vec3 l = delta / max(0.0001,dist);
        float radiusFraction = dist / pos.w;
        float edge = max(0.0, (radiusFraction - 0.75) * 4.0);
        float fade = 1.0 - edge * edge;
        float attenuation = fade * fade / max(0.001, 3.0 * radiusFraction);
        vec3 power = scene.lights[i].color.rgb * attenuation;
        lighting += power * max(dot(n,l),0.0);
        if (material.specular.a > 0.0 && dot(n,l) > 0.0)
            spec += max(power,vec3(0)) * pow(max(dot(n,normalize(l+view)),0.0),material.specular.a);
    }
    vec3 surface = material.ambient.rgb * scene.ambient.rgb + material.diffuse.rgb * lighting;
    vec3 emission = material.emissive.rgb * material.emissive.a;
    if (vertexMode == 1) emission = tint.rgb;
    if (vertexMode == 2) surface *= tint.rgb;
    vec3 rgb = base.rgb * (surface + emission) + texture(glowMap,glowCoord).rgb;
    rgb += spec * material.specular.rgb * bump.a;
    float fog = clamp((length(eyePosition)-scene.range.x) / max(1.0,scene.range.y-scene.range.x),0.0,1.0);
    rgb = max(mix(rgb,scene.fog.rgb,fog),vec3(0));
    // Stock diffuse maps and light values are authored in display space.
    if (scene.range.z > 0.5)
        rgb = mix(rgb / 12.92, pow((rgb + 0.055) / 1.055, vec3(2.4)), greaterThan(rgb, vec3(0.04045)));
    outColor = vec4(rgb,alpha);
#endif
}
