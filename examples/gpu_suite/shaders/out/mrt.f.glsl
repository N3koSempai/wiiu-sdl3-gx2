#version 330
#ifdef GL_ARB_shading_language_420pack
#extension GL_ARB_shading_language_420pack : require
#endif

layout(binding = 0, std140) uniform Tint
{
    vec4 tint;
} _15;

layout(location = 0) out vec4 outColor0;
in vec4 vColor;
layout(location = 1) out vec4 outColor1;

void main()
{
    outColor0 = vColor * _15.tint;
    outColor1 = vec4(vec3(1.0) - vColor.xyz, 1.0);
}

