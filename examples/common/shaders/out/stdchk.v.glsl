#version 330
#ifdef GL_ARB_shading_language_420pack
#extension GL_ARB_shading_language_420pack : require
#endif

out float vPatch;
layout(location = 1) in float inPatch;
layout(location = 0) in vec2 inPos;

void main()
{
    vPatch = inPatch;
    gl_Position = vec4(inPos, 0.0, 1.0);
}

