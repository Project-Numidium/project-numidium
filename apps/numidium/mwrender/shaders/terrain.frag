#version 450
layout(location=0) in vec3 eye;
layout(location=1) in vec3 n;
layout(location=2) in vec3 tint;
layout(location=3) in vec2 st;
layout(location=0) out vec4 outColor;
layout(binding=0) uniform Lighting
{
    vec4 ambient, sun, directionCount, fog, range;
    vec4 lights[256];
} scene;
layout(binding=1) uniform Tile { vec4 uv; vec4 blend; } tile;
layout(binding=2) uniform sampler2D diffuseMap;
layout(binding=3) uniform sampler2D blendMap;

void main()
{
    // Larger LOD meshes share their stitched index buffer across the cell-sized material regions.
    vec2 local = st * tile.uv.z - tile.uv.xy;
    vec2 tex = local * tile.uv.w;
    vec4 base = texture(diffuseMap, tex);
    vec2 coord = (local - .5 + tile.blend.xy) * tile.blend.z + .5;
    float weight = texture(blendMap, coord).r;
    if (any(lessThan(local,vec2(0))) || any(greaterThanEqual(local,vec2(1)))) discard;
    if (tile.blend.w > 0 && weight == 0) discard;
    vec3 normal = normalize(n);
    vec3 light = scene.ambient.rgb + scene.sun.rgb * max(dot(normal,scene.directionCount.xyz),0);
    for (int i=0; i<int(scene.directionCount.w); ++i)
    {
        vec4 p = scene.lights[2*i];
        vec3 delta = p.xyz - eye;
        float d = length(delta) / p.w;
        if (d >= 1) continue;
        float edge = max(0.0, (d-.75)*4);
        float fade = 1-edge*edge;
        light += scene.lights[2*i+1].rgb * (fade*fade/max(.001,3*d)) * max(dot(normal,normalize(delta)),0);
    }
    float fog = clamp((length(eye)-scene.range.x)/max(1.0,scene.range.y-scene.range.x),0,1);
    vec3 rgb = max(mix(base.rgb*tint*light,scene.fog.rgb,fog),vec3(0));
    if (scene.range.z > .5)
        rgb = mix(rgb/12.92,pow((rgb+.055)/1.055,vec3(2.4)),greaterThan(rgb,vec3(.04045)));
    outColor = vec4(rgb,weight);
}
