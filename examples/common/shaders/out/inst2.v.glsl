#version 330
#ifdef GL_ARB_shading_language_420pack
#extension GL_ARB_shading_language_420pack : require
#endif

layout(binding = 0, std140) uniform Xform
{
    mat4 mvp;
} _34;

out vec4 vColor;
layout(location = 1) in vec4 inColor;
layout(location = 0) in vec2 inPos;

void main()
{
    vColor = inColor;
    float off = (float(gl_InstanceID) * 0.4000000059604644775390625) - 0.800000011920928955078125;
    gl_Position = _34.mvp * vec4(inPos + vec2(off, 0.0), 0.0, 1.0);
}

