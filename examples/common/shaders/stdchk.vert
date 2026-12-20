#version 450
layout(location = 0) in vec2 inPos;
layout(location = 1) in float inPatch;
layout(location = 0) out float vPatch;
void main() {
    vPatch = inPatch;
    gl_Position = vec4(inPos, 0.0, 1.0);
}
