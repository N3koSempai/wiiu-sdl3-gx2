#version 430

layout(binding = 1, std430) readonly buffer Tint
{
    float t[];
} _22;

layout(binding = 0) uniform sampler2D tex0;

layout(location = 0) out vec4 outColor;

void main()
{
    outColor = texture(tex0, vec2(0.5)) * vec4(_22.t[0], _22.t[1], _22.t[2], 1.0);
}

