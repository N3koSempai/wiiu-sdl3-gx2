#version 450
layout(location = 0) in vec2 vUV;
layout(location = 1) in vec4 vCol;
layout(location = 0) out vec4 o;
layout(set = 2, binding = 0) uniform sampler2D tex0;
void main() { o = texture(tex0, vUV) * vCol; }
