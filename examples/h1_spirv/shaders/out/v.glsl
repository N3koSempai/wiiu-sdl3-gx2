#version 330
#ifdef GL_ARB_shading_language_420pack
#extension GL_ARB_shading_language_420pack : require
#endif

layout(binding = 0, std140) uniform Xform
{
    mat4 mvp;
} _25;

out vec3 vColor;
layout(location = 1) in vec3 inColor;
layout(location = 0) in vec2 inPos;

void main()
{
    vColor = inColor;
    gl_Position = _25.mvp * vec4(inPos, 0.0, 1.0);
}

