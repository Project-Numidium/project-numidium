layout(set=1,binding=0) uniform Frame
{
    mat4 inverseView, view;
    vec4 projection, offset, enabled, adjust, bloom, grade; // enabled.y is the mirror UV scale, zero if unavailable
    mat4 previousFromCurrent;
    vec4 reconstruction;
    vec4 shading; // AO radius, slice count, contact reach, temporal strength
    vec4 optics; // absorption, wave strength, reflection roughness, underwater haze
    vec4 detail; // spatial AA, sharpening, scaled world
    vec4 jitter; // raster displacement (xy) and maximum wave displacement (z) in normalized view coordinates
    vec4 sun; // world direction, daylight visibility
    vec4 lens; // glare, flare, adaptation, elapsed seconds
    vec4 volume; // extinction, shafts, depth tile rows, history validity
    vec4 clouds; // coverage, density, base altitude, lighting
    vec4 drift; // wind offset and cloud quality
    vec4 indirect; // screen specular, reflection probe, screen diffuse, diffuse probe
    vec4 trace; // quality, previous probe valid, camera travel
    vec4 cycle; // twilight, warmth, darkness, cloud rim
    vec4 scatter; // local strength, shadow strength, anisotropy, indoor dust
    vec4 mist; // ground, water, moon, submerged sunlight
    vec4 media; // depth rows, range, underwater, number of placed volumes
    vec4 wisps; // height, turbulence, dispersion, coverage
    vec4 mistOffset; // integrated horizontal wind and vertical rise
    vec4 sources[24]; // eye-space origin/radius, axis/length, linear color/density
    vec4 groundGrid; // world XY origin, inverse spacing, width
    vec4 heights[144]; // 24 x 24 terrain samples, packed four per vector
    vec4 monochromeTint; // display RGB multipliers and enable flag
} fx;
#define LIGHT_BINDING 1
#include "lighting.glsl"
layout(set=1,binding=2) uniform Environment
{
    vec4 sky, cloud, weather, water, rotation, rippleCount, ripples[32], sunSpecular;
} env;
