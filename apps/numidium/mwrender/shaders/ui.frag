#version 450
layout(location=0) in vec4 color;
layout(location=1) in vec2 texCoord;
layout(binding=0) uniform sampler2D image;
layout(push_constant) uniform Output { uint srgb; } target;
layout(location=0) out vec4 outColor;

void main()
{
    vec4 pixel = texture(image, texCoord) * color;
    if (target.srgb != 0)
        pixel.rgb = mix(pixel.rgb / 12.92, pow((pixel.rgb + 0.055) / 1.055, vec3(2.4)),
            greaterThan(pixel.rgb, vec3(0.04045)));
    outColor = pixel;
}
