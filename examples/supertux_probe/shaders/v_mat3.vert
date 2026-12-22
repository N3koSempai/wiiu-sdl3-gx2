#version 450
/* Same transform SuperTux's vertex shader does: vec3(position, 1) * matrix, with a mat3 uniform. */
layout(location = 0) in vec2 pos;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec4 col;
layout(location = 0) out vec2 vUV;
layout(location = 1) out vec4 vCol;
layout(set = 1, binding = 0) uniform M { mat3 mvp; };
void main() {
    vec3 p = vec3(pos, 1.0) * mvp;
    gl_Position = vec4(p.xy, 0.0, 1.0);
    vUV = uv;
    vCol = col;
}
