#version 450
// Ubicaciones NO contiguas (0 y 2): comprueba el mapa ubicación SDL -> entrada GX2.
layout(location = 0) in vec3 inPos;
layout(location = 2) in vec4 inColor;
layout(location = 0) out vec4 vColor;
layout(set = 1, binding = 0) uniform Xform { mat4 mvp; };
void main() {
    vColor = inColor;
    gl_Position = mvp * vec4(inPos, 1.0);
}
