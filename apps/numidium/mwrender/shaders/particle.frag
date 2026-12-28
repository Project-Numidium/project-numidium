#version 450
layout(binding=0) uniform Lighting { vec4 ambient, sun, directionCount, fog, range; } scene;
layout(binding=2) uniform sampler2D diffuseMap;
layout(location=0) in vec2 texCoord;
layout(location=1) in vec4 color;
layout(location=0) out vec4 outColor;

void main()
{
    vec4 c = texture(diffuseMap,texCoord)*color;
    if (scene.range.z > .5)
        c.rgb = mix(c.rgb/12.92,pow((max(c.rgb,vec3(0))+.055)/1.055,vec3(2.4)),greaterThan(c.rgb,vec3(.04045)));
    outColor = c;
}
