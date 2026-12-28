#version 450
layout(location=1) in vec2 texCoord;
layout(set=0, binding=0) uniform sampler2D legacyColor;
layout(set=1, binding=0) uniform sampler2D legacyDepth;
layout(push_constant) uniform Output { uint srgb; uint reversed; } target;
layout(location=0) out vec4 outColor;

void main()
{
    // Actors still use the GL camera. Both projections have the same near/far planes.
    float depth = texture(legacyDepth, texCoord).r;
    gl_FragDepth = target.reversed != 0 ? depth : 1.0 - depth;
    vec3 rgb = texture(legacyColor, texCoord).rgb;
    if (target.srgb != 0)
        rgb = mix(rgb / 12.92, pow((rgb + 0.055) / 1.055, vec3(2.4)), greaterThan(rgb, vec3(0.04045)));
    outColor = vec4(rgb, 1);
}
