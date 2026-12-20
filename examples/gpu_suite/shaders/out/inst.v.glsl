#version 330
#ifdef GL_ARB_shading_language_420pack
#extension GL_ARB_shading_language_420pack : require
#endif

layout(binding = 0, std140) uniform Xform
{
    mat4 mvp;
} _24;

out vec4 vColor;
layout(location = 1) in vec4 inColor;
layout(location = 0) in vec3 inPos;
layout(location = 2) in vec2 inOffset;

void main()
{
    vColor = inColor;
    gl_Position = _24.mvp * vec4(inPos + vec3(inOffset, 0.0), 1.0);
    gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;
    gl_Position.y = -gl_Position.y;
}

