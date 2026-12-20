#version 450
// Convención SDL_gpu para SPIR-V: uniform buffers del vértice en set=1.
layout(location = 0) in vec2 inPos;
layout(location = 1) in vec2 inUV;
layout(location = 0) out vec2 vUV;
layout(set = 1, binding = 0) uniform Xform { mat4 mvp; };
void main() {
    vUV = inUV;
    gl_Position = mvp * vec4(inPos, 0.0, 1.0);
}
