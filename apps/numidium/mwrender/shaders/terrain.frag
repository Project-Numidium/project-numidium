#version 450
#extension GL_GOOGLE_include_directive : require
layout(location=0) in vec3 eye;
layout(location=1) in vec3 n;
layout(location=2) in vec3 tint;
layout(location=3) in vec2 st;
layout(location=0) out vec4 outColor;
#include "lighting.glsl"
layout(set=1,binding=1) uniform Tile { vec4 uv; vec4 blend; vec4 grid; } tile;
layout(set=1,binding=2) uniform sampler2D diffuseMap[4];
layout(set=1,binding=3) uniform sampler2D blendMap;

#ifndef LOCAL_MAP
#include "environment.glsl"
#include "materials.glsl"
#endif

vec3 layerColor(vec3 value, vec3 scale, vec3 offset)
{
#ifdef LOCAL_MAP
    return value*scale+offset;
#else
    return encode(sceneColor(value)*scale+offset);
#endif
}

void main()
{
    // Larger LOD meshes share their stitched index buffer across the cell-sized material regions.
    float coverage = 1;
    vec2 local = st * tile.uv.z - tile.uv.xy;
    vec2 tex = local * tile.uv.w;
    vec2 dx = dFdx(tex), dy = dFdy(tex);
    vec2 coord = (local - .5 + tile.blend.xy) * tile.blend.z + .5;
    vec4 weights = texture(blendMap, coord);
    float count = abs(tile.blend.w);
#ifndef LOCAL_MAP
    vec3 position = (atmosphere.toMain*vec4(eye,1)).xyz;
    vec3 plane = cross(dFdx(position),dFdy(position));
    plane /= max(length(plane),1e-12);
#endif
    if (any(lessThan(local,vec2(0))) || any(greaterThanEqual(local,vec2(1)))) discard;
    if (tile.blend.w < 0 && !any(greaterThan(weights,vec4(0)))) discard;
    vec3 normal = normalize(n);
#ifdef LOCAL_MAP
    if (tile.blend.w > 0) weights.r = 1;
    vec3 scale = tint*(.3 + .7*max(dot(normal,normalize(vec3(-.3,-.3,.7))),0));
    vec3 offset = vec3(0);
#else
    normal = mat3(atmosphere.toMain)*normal;
    float cosine = max(dot(normal,scene.directionCount.xyz),0);
    vec3 light = ambientLight(scene.ambient.rgb,normal) + directLight() * (cosine > 0 ? cosine*visibility(position,normal,plane) : 0);
    int remaining = int(scene.sun.w);
    light += surfaceBounce(position,normal,false);
    LightList candidates = lightsAt(position);
    for (int i=nextLight(candidates); i<int(scene.directionCount.w); i=nextLight(candidates))
    {
        vec4 p = scene.lights[2*i];
        vec3 delta = p.xyz - position;
        float d = length(delta) / p.w;
        if (d >= 1) continue;
        vec3 l = normalize(delta);
        float cone = scene.lights[2*i+1].w > 0 ? spotFactor(i,position,l) : 1.;
        if (cone <= 0) continue;
        light += lightPower(scene.lights[2*i+1].rgb) * localFalloff(d) * max(dot(normal,l),0) * cone;
        if (--remaining == 0) break;
    }
    Fog fog = computeFog(eye,false,gl_FragCoord.xy*atmosphere.viewport.xy);
    vec3 scale = clampLighting(sceneColor(tint)*light)*fog.scale;
    vec3 offset = fog.offset;
    vec2 wet = rainFilm(position,normal);
    if (wet.x > 0)
    {
        vec3 v = normalize(-position);
        vec3 sun = scene.directionCount.xyz;
        scale *= 1-.27*wet.x-.12*wet.y;
        offset += microfacet(normal,sun,v,vec3(.038),mix(.42,.17,wet.y))
            * directLight() * (wet.x*fog.scale*visibility(position,normal,plane));
        coverage = reflectionMask(.14*wet.x+.8*wet.y,dot(normal,v));
    }
#endif
    // Constant sampler indices also work without descriptor indexing.
    // Weight in the target space to match the additive overflow passes.
    vec3 color = layerColor(textureGrad(diffuseMap[0],tex,dx,dy).rgb,scale,offset)*weights.r;
    if (count > 1) color += layerColor(textureGrad(diffuseMap[1],tex,dx,dy).rgb,scale,offset)*weights.g;
    if (count > 2) color += layerColor(textureGrad(diffuseMap[2],tex,dx,dy).rgb,scale,offset)*weights.b;
    if (count > 3) color += layerColor(textureGrad(diffuseMap[3],tex,dx,dy).rgb,scale,offset)*weights.a;
#ifndef LOCAL_MAP
    if (tile.grid.w > 0)
    {
        vec2 cell = tile.grid.xy+st*tile.grid.z;
        vec2 stepSize = max(fwidth(st),vec2(1e-7));
        vec2 pageEdge = min(st,1-st)/stepSize;
        vec2 cellEdge = abs(fract(cell+.5)-.5)/(stepSize*tile.grid.z);
        if (tile.grid.w >= 2 && min(pageEdge.x,pageEdge.y) < 1)
            color = vec3(1,.5,0);
        if (mod(tile.grid.w,2) > 0 && min(cellEdge.x,cellEdge.y) < 1)
            color = vec3(1,1,0);
    }
#endif
    outColor = vec4(color,coverage);
}
