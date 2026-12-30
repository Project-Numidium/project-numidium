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
layout(std140,set=1,binding=1) uniform Table { Surface surfaces[24]; };
layout(set=1,binding=2) uniform sampler2D textures[96];
#define material surfaces[surfaceID]
#define baseMap textures[nonuniformEXT(4u*surfaceID)]
#define normalMap textures[nonuniformEXT(4u*surfaceID+1u)]
#define packedMap textures[nonuniformEXT(4u*surfaceID+3u)]
#define glowMap textures[nonuniformEXT(4u*surfaceID+2u)]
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
layout(set=1,binding=7) uniform sampler2D packedMap;
#endif

#if !defined(DEPTH_ONLY) && !defined(LOCAL_MAP)
#include "environment.glsl"
#include "materials.glsl"

// Alpha in the linear ORMH companion is height (white at the top).
// Use the original gradients through the march to keep mip choice stable.
vec2 parallaxUV(vec3 v, vec2 du, vec2 dv, float strength)
{
    int count = int(mix(16,8,clamp(v.z,0,1)));
    float stepSize = 1.0/count;
    vec2 stepUV = v.xy / max(.27,v.z) * (.05*strength*stepSize);
    vec2 p = texCoord;
    float before = 1-textureGrad(packedMap,p,du,dv).a;
    for (int i=1; i<=count; ++i)
    {
        p -= stepUV;
        float after = 1-textureGrad(packedMap,p,du,dv).a - i*stepSize;
        if (after <= 0)
            return p + stepUV*clamp(-after/max(1e-5,before-after),0,1);
        before = after;
    }
    return p;
}
#endif

#if !defined(DEPTH_ONLY) && !defined(LOCAL_MAP)
// The strand direction follows increasing V. Combining the view and light
// inclinations gives a broad highlight across the fibres, even at grazing angles.
// specular = transmission, highlight strength, diffuse wrap, layer strength.
vec2 strandResponse(vec3 n, vec3 strand, vec3 l, vec3 view, int flags)
{
    float facing = dot(n,l);
    float wrap = material.specular.z;
    float diffuse = max(0,(facing+wrap)/(1+wrap)) + material.specular.x*max(-facing,0);
    float tl = dot(strand,l), tv = dot(strand,view);
    // A bundle still intercepts light at grazing incidence to the mesh.
    float crossSection = sqrt(max(0,1-tl*tl));
    diffuse = mix(diffuse,crossSection,wrap);
    float sheen;
    if ((flags & 256) != 0)
        sheen = textureLod(glowMap,clamp(.5+.5*vec2(tl,tv),.002,.998),0).a;
    else
    {
        float sinProduct = crossSection*sqrt(max(0,1-tv*tv));
        sheen = pow(max(0,sinProduct-tl*tv),12);
    }
    return vec2(diffuse,sheen*material.specular.y*diffuse);
}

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
    int flags = int(material.flags.w);
    bool mapped = (flags & 32) != 0;
    bool foliage = (flags & 64) != 0;
    bool strands = (flags & 128) != 0;
    vec3 strand = vec3(0);
    vec4 detail = vec4(.5,0,0,0);
    if ((flags & 512) != 0)
        detail = textureGrad(packedMap,texCoord,du,dv);
    float relief = mapped && material.flags.x == 0 && (flags & 12) == 0
        ? atmosphere.surface.w * (1-smoothstep(350,1450,length(eyePosition))) : 0;
    vec2 uv = texCoord;
    vec4 bump = texture(normalMap, uv);
    if (strands || material.flags.z > 0.5 || relief > 0)
    {
        // Recover the tangent frame from the selected UV stream, including mirrored islands.
        vec3 x = cross(dy, n), y = cross(n, dx);
        vec3 t = x * du.x + y * dv.x;
        vec3 b = x * du.y + y * dv.y;
        if (strands)
        {
            // Use the actual longitudinal UV derivative, including mirrored islands.
            vec3 along = (dy*du.x-dx*dv.x)*sign(du.x*dv.y-du.y*dv.x);
            strand = along - n*dot(along,n);
        }
        float scale = max(dot(t,t), dot(b,b));
        if (scale > 1e-15)
        {
            if (relief > 0)
            {
                vec3 v = normalize(-eyePosition);
                vec3 tangent = vec3(vec2(dot(v,t),dot(v,b))*inversesqrt(scale),dot(v,n));
                uv = parallaxUV(tangent,du,dv,relief);
                base = textureGrad(baseMap,uv,du,dv);
                bump = textureGrad(normalMap,uv,du,dv);
            }
            if (material.flags.z > 0.5)
            {
                vec3 m = bump.xyz * 2.0 - 1.0;
                n = normalize((m.x*t - m.y*b)*inversesqrt(scale) + m.z*n);
            }
        }
    }
    if (strands)
    {
        if (dot(strand,strand) < 1e-14)
            strand = cross(n,abs(n.x) < .95 ? vec3(1,0,0) : vec3(0,1,0));
        // Keep two-sided cards lit from the visible side. Vary the highlight
        // along the fibres without disturbing the silhouette or alpha test.
        if (dot(n,eyePosition) > 0) n = -n;
        strand = normalize(strand);
        strand = mat3(atmosphere.toMain)*normalize(strand+n*((detail.r-.5)*.6-dot(n,strand)));
    }
    float gloss = material.specular.a;
    if (hdr() && gloss > 0 && material.flags.z > .5)
    {
        vec3 sx = dFdx(n), sy = dFdy(n);
        gloss /= 1+gloss*min(.25,.125*(dot(sx,sx)+dot(sy,sy)));
    }
    n = mat3(atmosphere.toMain)*n;
    vec3 position = (atmosphere.toMain*vec4(eyePosition,1)).xyz;
    if ((flags & 12) != 0 && (flags & 16) == 0 && skipTransparent(eyePosition)) discard;
    int vertexMode = flags & 3;
    float alpha = base.a * material.diffuse.a * (vertexMode == 2 ? tint.a : 1.0);
    if (!acceptAlpha(int(material.flags.x), alpha, material.flags.y)) discard;
    // The two colour passes partition the same tested silhouette. The opaque
    // draw owns the centres and the sorted draw retains fractional coverage.
    if ((flags & 1024) != 0 && ((flags & 4) != 0) == (alpha >= .9)) discard;
    vec3 view = mat3(atmosphere.toMain)*normalize(-eyePosition);
    float cosine = max(dot(n,scene.directionCount.xyz),0);
    vec3 plane = mat3(atmosphere.toMain)*cross(dx,dy);
    plane = hdr() ? plane*inversesqrt(max(dot(plane,plane),1e-20)) : vec3(0);
    vec2 wet = !strands && (flags & 12) == 0 ? rainFilm(position,geometric) : vec2(0);
    float response = !strands && (flags & 8) == 0 ? atmosphere.surface.z : 0;
    vec3 orm = vec3(1,gloss > 0 ? clamp(pow(2/(gloss+2),.25),.15,.9) : .78,0);
    if (mapped && response > 0) orm = textureGrad(packedMap,uv,du,dv).rgb;
    float roughness = mix(orm.y,min(orm.y,.35),wet.x)*(1-.58*wet.y);
    vec3 f0 = mix(vec3(.04),sceneColor(base.rgb),orm.z);
    float physical = max(wet.x,response);
    float wrap = foliage ? atmosphere.leaves.y : 0;
    float trans = foliage ? atmosphere.leaves.x : 0;
    vec3 sunlight = directLight() * (strands || cosine+wrap+trans > 0 ? visibility(position,geometric,plane) : 0);
    float incidence = dot(n,scene.directionCount.xyz);
    vec3 lighting = sunlight * max(0,(incidence+.35*wrap)/(1+.35*wrap));
    if (trans > 0)
    {
        float forward = max(0,dot(-view,scene.directionCount.xyz));
        lighting += sunlight * vec3(.86,1,.63) * trans * max(-incidence,0)*(.45+forward*forward);
    }
    vec3 brdf = physical > 0 ? sunlight*microfacet(n,scene.directionCount.xyz,view,f0,roughness) : vec3(0);
    vec3 spec = vec3(0);
    if (strands)
    {
        vec2 weights = strandResponse(n,strand,scene.directionCount.xyz,view,flags);
        lighting = sunlight*weights.x;
        spec = sunlight*weights.y;
    }
    else if (material.specular.a > 0 && cosine > 0)
        spec = sunlight*highlight(n,scene.directionCount.xyz,view,gloss);
    lighting += surfaceBounce(position,geometric,(flags & 2048)!=0);
    int remaining = int(scene.sun.w);
    LightList candidates = lightsAt(position);
    for (int i=nextLight(candidates); i<int(scene.directionCount.w); i=nextLight(candidates))
    {
        vec4 pos = scene.lights[2*i];
        vec3 delta = pos.xyz - position;
        float dist = length(delta);
        if (dist >= pos.w) continue;
        vec3 l = delta / max(0.0001,dist);
        float attenuation = localFalloff(dist/pos.w);
        if (scene.lights[2*i+1].w > 0)
        {
            attenuation *= spotFactor(i,position,l);
            if (attenuation <= 0) continue;
        }
        vec3 power = lightPower(scene.lights[2*i+1].rgb) * attenuation;
        if (strands)
        {
            vec2 weights = strandResponse(n,strand,l,view,flags);
            lighting += power*weights.x;
            spec += max(power,vec3(0))*weights.y;
        }
        else
        {
            lighting += power * (max(dot(n,l),0.0) + trans*.32*max(-dot(n,l),0.0));
            if (physical > 0)
                brdf += max(power,vec3(0))*microfacet(n,l,view,f0,roughness);
            if (material.specular.a > 0.0 && dot(n,l) > 0.0)
                spec += max(power,vec3(0)) * highlight(n,l,view,gloss);
        }
        if (--remaining == 0) break;
    }
    if (strands)
    {
        vec3 fibre = mix(base.rgb,vec3(detail.g),detail.a*material.specular.w);
        vec3 ambient = ambientLight(scene.ambient.rgb,n);
        vec3 albedo = sceneColor(fibre*material.diffuse.rgb);
        float mask = material.flags.z > .5 ? bump.a : .5;
        // The outer fibre reflects some of the room light without the pigment tint.
        vec3 reflection = spec + ambient*material.specular.y;
        vec3 rgb = albedo*clampLighting(ambient+lighting) + reflection*mask*sceneColor(fibre);
        outColor = vec4(fogged(rgb,eyePosition,false),(flags & 4) != 0 ? alpha : 1);
        return;
    }
    vec3 surface = ambientLight(material.ambient.rgb * scene.ambient.rgb,n) + sceneColor(material.diffuse.rgb) * lighting;
    vec3 emission = material.emissive.rgb * material.emissive.a;
    if (vertexMode == 1) emission = tint.rgb;
    if (vertexMode == 2) surface *= sceneColor(tint.rgb);
    surface *= mix(1,orm.x*(1-orm.z),response)*(1-.26*wet.x-.1*wet.y);
    vec3 glow = texture(glowMap,glowCoord+(material.specular.a < 0 ? vec2(0) : uv-texCoord)).rgb;
    if (material.specular.a < 0.0) glow *= material.specular.rgb;
    // Vertex colour and environment maps share these inputs with lamps.
    // Only boost authored emission and glow maps, never their opacity.
    float boost = atmosphere.materialLight.z;
    vec3 emitted = sceneColor(emission)*(vertexMode == 1 ? 1 : 1+boost);
    vec3 radiance = sceneColor(glow)*(material.specular.a < 0 ? 1 : 1+boost);
    vec3 rgb = sceneColor(base.rgb) * clampLighting(surface + emitted) + radiance;
    rgb += mix(spec * sceneColor(material.specular.rgb) * bump.a, brdf, physical);
    if ((flags & 12) == 0 && atmosphere.leaves.z+atmosphere.leaves.w > 0)
    {
        float sheen = (1-roughness)*(1-roughness) * (orm.z+.5*physical) + .36*wet.y;
        alpha = reflectionMask(sheen,dot(n,view));
    }
    rgb = fogged(rgb,eyePosition,(flags & 8) != 0);
    outColor = vec4(rgb,alpha);
#endif
#endif
}
