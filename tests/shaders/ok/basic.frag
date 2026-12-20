#version 450
// Convención SDL_gpu para SPIR-V: uniform buffers del fragmento en set=3.
layout(location = 0) in vec3 vColor;
layout(location = 0) out vec4 outColor;
layout(set = 3, binding = 0) uniform Tint { vec4 tint; };
void main() {
    outColor = vec4(vColor, 1.0) * tint;
}
