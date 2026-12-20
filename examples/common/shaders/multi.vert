#version 450
// Atributos: pos (por vértice), color vec4 (float o unorm8), offset (por vértice o por instancia).
layout(location = 0) in vec2 inPos;
layout(location = 1) in vec4 inColor;
layout(location = 2) in vec2 inOffset;
layout(location = 0) out vec4 vColor;
layout(set = 1, binding = 0) uniform Xform { mat4 mvp; };
void main() {
    vColor = inColor;
    gl_Position = mvp * vec4(inPos + inOffset, 0.0, 1.0);
    gl_PointSize = 14.0;
}
