// Matches MWRender::lightingVectors. The grid shares the light uniform
// with water, scene geometry, reflections and previews.
#ifndef LIGHT_BINDING
#define LIGHT_BINDING 0
#endif
layout(set=1,binding=LIGHT_BINDING,std140) uniform Lighting
{
    vec4 ambient, sun, directionCount, fog, range;
    vec4 lights[256]; // pairs of position/radius and power/(1 + cone exponent, zero for point)
    vec4 grid; // projection scales, columns, rows (zero for ordinary forward)
    uvec4 cells[720];
    vec3 vegetation;
    float quadraticAttenuation; // packed into the last component, zero for inverse distance
} scene;

struct LightList
{
    uvec4 bits;
    int nextIndex;
};

LightList lightsAt(vec3 position)
{
    // Reflected samples behind the main eye have no positive projection.
    // Also avoid the lookup for empty views and single-light scenes.
    if (scene.grid.z == 0 || scene.directionCount.w <= 1 || position.z >= 0)
        return LightList(uvec4(0),0);
    float depth = -position.z;
    vec2 uv = .5 + .5 * scene.grid.xy * position.xy / depth;
    ivec2 size = ivec2(scene.grid.zw);
    ivec2 xy = ivec2(clamp(uv * size,vec2(0),vec2(size-1)));
    int slices = scene.cells.length() / (size.x * size.y);
    int z = clamp(int(floor(log2(max(depth,1))))-3,0,slices-1);
    return LightList(scene.cells[(z*size.y+xy.y)*size.x+xy.x],-1);
}

// Iterate set bits in light-list order. A nonnegative cursor selects the
// original forward path, including its per-fragment light limit.
int nextLight(inout LightList list)
{
    if (list.nextIndex >= 0)
        return list.nextIndex++;
    int word = list.bits.x != 0 ? 0 : list.bits.y != 0 ? 1 : list.bits.z != 0 ? 2 : 3;
    uint bits = list.bits[word];
    if (bits == 0) return 128;
    list.bits[word] = bits & (bits-1u);
    return 32*word + findLSB(bits);
}
