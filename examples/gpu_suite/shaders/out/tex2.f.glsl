#version 330
#ifdef GL_ARB_shading_language_420pack
#extension GL_ARB_shading_language_420pack : require
#endif

layout(binding = 0) uniform sampler2D tex0;
layout(binding = 1) uniform sampler2D tex1;

layout(location = 0) out vec4 outColor;
in vec2 vUV;

void main()
{
    outColor = (texture(tex0, vUV) * 0.75) + (texture(tex1, vUV) * 0.25);
}

