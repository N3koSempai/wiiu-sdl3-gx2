#version 330
#ifdef GL_ARB_shading_language_420pack
#extension GL_ARB_shading_language_420pack : require
#endif

layout(binding = 1, std140) uniform ColorB
{
    vec4 add;
} _15;

layout(binding = 0, std140) uniform XformA
{
    mat4 mvp;
} _31;

out vec4 vColor;
layout(location = 1) in vec4 inColor;
layout(location = 0) in vec3 inPos;

void main()
{
    vColor = inColor + _15.add;
    gl_Position = _31.mvp * vec4(inPos, 1.0);
    gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;
    gl_Position.y = -gl_Position.y;
}

