#version 450
#ifdef INDEXED
#extension GL_EXT_nonuniform_qualifier : require
#endif
#extension GL_GOOGLE_include_directive : require
layout(location=0) in vec3 eyePosition;
layout(location=1) in vec3 eyeNormal;
layout(location=2) in vec4 tint;
layout(location=3) in vec2 texCoord;
layout(location=4) in vec2 glowCoord;
#ifndef DEPTH_ONLY
layout(location=0) out vec4 outColor;
#endif

#include "lighting.glsl"
#ifdef INDEXED
layout(location=5) flat in uint surfaceID;
struct Surface { vec4 diffuse, ambient, emissive, specular, flags, uvX, uvY; };
layout(std140,set=1,binding=1) uniform Table { Surface surfaces[32]; };
layout(set=1,binding=2) uniform sampler2D textures[96];
#define material surfaces[surfaceID]
#define baseMap textures[nonuniformEXT(3u*surfaceID)]
#define normalMap textures[nonuniformEXT(3u*surfaceID+1u)]
#define glowMap textures[nonuniformEXT(3u*surfaceID+2u)]
#else
layout(set=1,binding=1) uniform Material
{
    vec4 diffuse;
    vec4 ambient;
    vec4 emissive;
    vec4 specular;
    vec4 flags;
} material;
layout(set=1,binding=2) uniform sampler2D baseMap;
layout(set=1,binding=3) uniform sampler2D normalMap;
layout(set=1,binding=4) uniform sampler2D glowMap;
#endif

#if !defined(DEPTH_ONLY) && !defined(LOCAL_MAP)
#include "environment.glsl"
#endif

#if !defined(DEPTH_ONLY) && !defined(LOCAL_MAP)
// Only authored specular materials get a lobe. Limit its energy at grazing
// incidence and broaden high exponents as normal-map detail becomes subpixel.
float highlight(vec3 n, vec3 l, vec3 view, float exponent)
{
    vec3 h = l+view;
    h *= inversesqrt(max(1e-8,dot(h,h)));
    float lobe = pow(clamp(dot(n,h),0,1),exponent);
    if (!hdr()) return lobe;
    float fresnel = pow(1-clamp(dot(view,h),0,1),5);
    float nl = max(dot(n,l),0);
    float original = lobe * nl * (1+2*fresnel) * min(4,(exponent+8)/24);
    if (atmosphere.materialLight.y == 0) return original;
    // Map the filtered gloss exponent to GGX width. Bound the grazing
    // response for older materials with very large specular coefficients.
    float a2 = clamp(2/(exponent+2),.025,1);
    float nh = clamp(dot(n,h),0,1);
    float d = 1+(a2-1)*nh*nh;
    float nv = clamp(dot(n,view),0,1);
    float k = .5*sqrt(a2);
    float visibility = .25/(mix(nv,1,k)*mix(nl,1,k));
    float glossy = min(6,nl*visibility*(a2/(d*d))*(1+4*fresnel));
    return mix(original,glossy,atmosphere.materialLight.y);
}
#endif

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

#ifdef DEPTH_ONLY
// Estimate the opacity over one shadow texel. Sampling four smaller
// footprints keeps thin leaves stable as the light moves across a card.
float shadowCoverage()
{
    vec2 dx = dFdx(texCoord)*.5;
    vec2 dy = dFdy(texCoord)*.5;
    vec2 a = (dx+dy)*.5;
    vec2 b = (dx-dy)*.5;
    return .25 * (textureGrad(baseMap,texCoord+a,dx,dy).a + textureGrad(baseMap,texCoord-a,dx,dy).a
        + textureGrad(baseMap,texCoord+b,dx,dy).a + textureGrad(baseMap,texCoord-b,dx,dy).a);
}
#endif

void main()
{
#ifdef DEPTH_ONLY
    // The upper bits distinguish ordinary blending from additive effects.
    int flags = int(material.flags.w);
    if (material.flags.z < 0 || (flags & 8) != 0) discard;
    float opacity = material.diffuse.a * ((flags & 3) == 2 ? tint.a : 1.0);
    if (material.flags.x != 0.0)
    {
        float alpha = texture(baseMap,texCoord).a * opacity;
        if (!acceptAlpha(int(material.flags.x), alpha, material.flags.y)) discard;
    }
    else if ((flags & 4) != 0)
    {
        // A depth map cannot blend. Let opaque parts of blended surfaces
        // block light even when the material has no explicit alpha test.
        if (shadowCoverage() * opacity <= .5) discard;
    }
#else
    vec4 base = texture(baseMap, texCoord);
    if (material.flags.z < 0)
    {
        vec3 rgb = base.rgb * tint.rgb;
#ifndef LOCAL_MAP
        if (hdr()) rgb = sceneColor(rgb);
        else
#endif
        if (scene.range.z > .5) rgb = pow(max(rgb, vec3(0)), vec3(2.2));
        outColor = vec4(rgb, base.a * tint.a * clamp(-1-material.flags.z,0,1));
        return;
    }
    vec3 dx = dFdx(eyePosition), dy = dFdy(eyePosition);
    vec2 du = dFdx(texCoord), dv = dFdy(texCoord);
    vec3 n = length(eyeNormal) > 0.001 ? normalize(eyeNormal) : normalize(cross(dy,dx));
    if (!gl_FrontFacing) n = -n;
#ifdef LOCAL_MAP
    vec4 albedo = base * material.diffuse * ((int(material.flags.w) & 3) == 2 ? tint : vec4(1));
    if (!acceptAlpha(int(material.flags.x), albedo.a, material.flags.y)) discard;
    outColor = vec4(albedo.rgb * (.3 + .7 * max(dot(n, normalize(vec3(-.3,-.3,.7))),0)), albedo.a);
#else
    vec3 geometric = normalize(mat3(atmosphere.toMain)*n);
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
    float gloss = material.specular.a;
    if (hdr() && gloss > 0 && material.flags.z > .5)
    {
        vec3 sx = dFdx(n), sy = dFdy(n);
        gloss /= 1+gloss*min(.25,.125*(dot(sx,sx)+dot(sy,sy)));
    }
    n = mat3(atmosphere.toMain)*n;
    vec3 position = (atmosphere.toMain*vec4(eyePosition,1)).xyz;
    int flags = int(material.flags.w);
    if ((flags & 12) != 0 && (flags & 16) == 0 && skipTransparent(eyePosition)) discard;
    int vertexMode = flags & 3;
    float alpha = base.a * material.diffuse.a * (vertexMode == 2 ? tint.a : 1.0);
    if (!acceptAlpha(int(material.flags.x), alpha, material.flags.y)) discard;
    vec3 view = mat3(atmosphere.toMain)*normalize(-eyePosition);
    float cosine = max(dot(n,scene.directionCount.xyz),0);
    vec3 plane = mat3(atmosphere.toMain)*cross(dx,dy);
    plane = hdr() ? plane*inversesqrt(max(dot(plane,plane),1e-20)) : vec3(0);
    vec3 sunlight = sceneColor(scene.sun.rgb) * (cosine > 0 ? visibility(position,geometric,plane) : 0);
    vec3 lighting = sunlight * cosine;
    vec3 spec = vec3(0);
    if (material.specular.a > 0 && cosine > 0)
        spec = sunlight*highlight(n,scene.directionCount.xyz,view,gloss);
    int remaining = int(scene.sun.w);
    LightList candidates = lightsAt(position);
    for (int i=nextLight(candidates); i<int(scene.directionCount.w); i=nextLight(candidates))
    {
        vec4 pos = scene.lights[2*i];
        vec3 delta = pos.xyz - position;
        float dist = length(delta);
        if (dist >= pos.w) continue;
        vec3 l = delta / max(0.0001,dist);
        float radiusFraction = dist / pos.w;
        float edge = max(0.0, (radiusFraction - 0.75) * 4.0);
        float fade = 1.0 - edge * edge;
        float attenuation = fade * fade / max(0.001, 3.0 * radiusFraction);
        vec3 power = lightPower(scene.lights[2*i+1].rgb) * attenuation;
        lighting += power * max(dot(n,l),0.0);
        if (material.specular.a > 0.0 && dot(n,l) > 0.0)
            spec += max(power,vec3(0)) * highlight(n,l,view,gloss);
        if (--remaining == 0) break;
    }
    vec3 surface = ambientLight(material.ambient.rgb * scene.ambient.rgb,n) + sceneColor(material.diffuse.rgb) * lighting;
    vec3 emission = material.emissive.rgb * material.emissive.a;
    if (vertexMode == 1) emission = tint.rgb;
    if (vertexMode == 2) surface *= sceneColor(tint.rgb);
    vec3 glow = texture(glowMap,glowCoord).rgb;
    if (material.specular.a < 0.0) glow *= material.specular.rgb;
    // Vertex colour and environment maps share these inputs with lamps.
    // Only boost authored emission and glow maps, never their opacity.
    float boost = atmosphere.materialLight.z;
    vec3 emitted = sceneColor(emission)*(vertexMode == 1 ? 1 : 1+boost);
    vec3 radiance = sceneColor(glow)*(material.specular.a < 0 ? 1 : 1+boost);
    vec3 rgb = sceneColor(base.rgb) * clampLighting(surface + emitted) + radiance;
    rgb += spec * sceneColor(material.specular.rgb) * bump.a;
    rgb = fogged(rgb,eyePosition,(flags & 8) != 0);
    outColor = vec4(rgb,alpha);
#endif
#endif
}
