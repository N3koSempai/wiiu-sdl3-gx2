#version 330
#ifdef GL_ARB_shading_language_420pack
#extension GL_ARB_shading_language_420pack : require
#endif

layout(binding = 0, std140) uniform Xform
{
    mat4 mvp;
} _25;

out vec2 vUV;
layout(location = 1) in vec2 inUV;
layout(location = 0) in vec3 inPos;

void main()
{
    vUV = inUV;
    gl_Position = _25.mvp * vec4(inPos, 1.0);
    gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;
    gl_Position.y = -gl_Position.y;
}

