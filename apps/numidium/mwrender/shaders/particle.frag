#version 450
#extension GL_GOOGLE_include_directive : require
layout(set=1,binding=0) uniform Lighting { vec4 ambient, sun, directionCount, fog, range; } scene;
layout(set=1,binding=2) uniform sampler2D diffuseMap;
layout(location=0) in vec2 texCoord;
layout(location=1) in vec4 color;
layout(location=0) out vec4 outColor;

layout(location=2) in vec3 eyePosition;
layout(set=1,binding=1) uniform Blend { vec4 flags; } blend;
#include "environment.glsl"

void main()
{
    vec4 c = texture(diffuseMap,texCoord)*color;
    if (skipTransparent(eyePosition)) discard;
    c.rgb = fogged(sceneColor(c.rgb),eyePosition,blend.flags.x > 0);
    outColor = c;
}
