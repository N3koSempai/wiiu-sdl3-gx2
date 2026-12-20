#version 330
#ifdef GL_ARB_shading_language_420pack
#extension GL_ARB_shading_language_420pack : require
#endif

layout(binding = 0, std140) uniform Coord
{
    vec4 p;
} _21;

layout(binding = 0) uniform sampler2DArray tex0;

layout(location = 0) out vec4 outColor;
in vec2 vUV;

void main()
{
    outColor = texture(tex0, vec3(vUV, _21.p.x));
}

