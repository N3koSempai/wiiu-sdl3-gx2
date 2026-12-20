#version 450
// Instancia calculada con gl_InstanceIndex (lo que usaría SDL_gpu sin atributos por instancia).
layout(location = 0) in vec2 inPos;
layout(location = 1) in vec4 inColor;
layout(location = 0) out vec4 vColor;
layout(set = 1, binding = 0) uniform Xform { mat4 mvp; };
void main() {
    vColor = inColor;
    float off = float(gl_InstanceIndex) * 0.4 - 0.8;
    gl_Position = mvp * vec4(inPos + vec2(off, 0.0), 0.0, 1.0);
}
