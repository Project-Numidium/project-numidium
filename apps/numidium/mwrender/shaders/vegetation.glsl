#include "lighting.glsl"

// Use local coordinates so the depth, reflection and main views agree.
vec3 sway(vec3 p, float height, float flags)
{
    if ((int(flags) & 64) == 0 || scene.vegetation.x == 0) return p;
    float t = scene.range.w;
    vec2 direction = scene.vegetation.yz;
    direction = length(direction) > .01 ? normalize(direction) : vec2(1,0);
    float phase = dot(p.xy,direction)*.025;
    float gust = .6 + min(abs(scene.ambient.w),12.0) * .38;
    float bend = smoothstep(0.0, 125.0, height);
    vec2 flutter = vec2(-direction.y,direction.x) * cos(phase*.7+t*1.3);
    p.xy += scene.vegetation.x * gust * bend * (direction*(sin(phase+t*1.8)
        + .22*sin(p.z*.21+phase+t*4.7)) + .35*flutter);
    return p;
}
