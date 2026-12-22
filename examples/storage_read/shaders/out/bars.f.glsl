#version 430

layout(binding = 0, std430) readonly buffer Table
{
    float c[];
} _26;

layout(location = 0) out vec4 outColor;

void main()
{
    int b = int(gl_FragCoord.x) / 16;
    outColor = vec4(_26.c[3 * b], _26.c[(3 * b) + 1], _26.c[(3 * b) + 2], 1.0);
}

