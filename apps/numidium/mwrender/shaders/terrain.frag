#version 450
#extension GL_GOOGLE_include_directive : require
layout(location=0) in vec3 eye;
layout(location=1) in vec3 n;
layout(location=2) in vec3 tint;
layout(location=3) in vec2 st;
layout(location=0) out vec4 outColor;
layout(set=1,binding=0) uniform Lighting
{
    vec4 ambient, sun, directionCount, fog, range;
    vec4 lights[256];
} scene;
layout(set=1,binding=1) uniform Tile { vec4 uv; vec4 blend; vec4 grid; } tile;
layout(set=1,binding=2) uniform sampler2D diffuseMap;
layout(set=1,binding=3) uniform sampler2D blendMap;

#ifndef LOCAL_MAP
#include "environment.glsl"
#endif

void main()
{
    // Larger LOD meshes share their stitched index buffer across the cell-sized material regions.
    vec2 local = st * tile.uv.z - tile.uv.xy;
    vec2 tex = local * tile.uv.w;
    vec4 base = texture(diffuseMap, tex);
    vec2 coord = (local - .5 + tile.blend.xy) * tile.blend.z + .5;
    float weight = texture(blendMap, coord).r;
#ifndef LOCAL_MAP
    vec3 position = (atmosphere.toMain*vec4(eye,1)).xyz;
    vec3 plane = cross(dFdx(position),dFdy(position));
    plane /= max(length(plane),1e-12);
#endif
    if (any(lessThan(local,vec2(0))) || any(greaterThanEqual(local,vec2(1)))) discard;
    if (tile.blend.w > 0 && weight == 0) discard;
    vec3 normal = normalize(n);
#ifdef LOCAL_MAP
    outColor = vec4(base.rgb*tint*(.3 + .7*max(dot(normal,normalize(vec3(-.3,-.3,.7))),0)), tile.blend.w>0 ? weight : 1);
#else
    normal = mat3(atmosphere.toMain)*normal;
    float cosine = max(dot(normal,scene.directionCount.xyz),0);
    vec3 light = scene.ambient.rgb + scene.sun.rgb * (cosine > 0 ? cosine*visibility(position,normal,plane) : 0);
    int remaining = int(scene.sun.w);
    for (int i=0; i<int(scene.directionCount.w); ++i)
    {
        vec4 p = scene.lights[2*i];
        vec3 delta = p.xyz - position;
        float d = length(delta) / p.w;
        if (d >= 1) continue;
        float edge = max(0.0, (d-.75)*4);
        float fade = 1-edge*edge;
        light += scene.lights[2*i+1].rgb * (fade*fade/max(.001,3*d)) * max(dot(normal,normalize(delta)),0);
        if (--remaining == 0) break;
    }
    vec3 color = base.rgb*clampLighting(tint*light);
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
    outColor = vec4(fogged(color,eye,false),weight);
#endif
}
