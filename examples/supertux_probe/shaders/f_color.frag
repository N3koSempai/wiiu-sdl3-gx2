#version 450
layout(location = 0) in vec2 vUV;
layout(location = 1) in vec4 vCol;
layout(location = 0) out vec4 o;
void main() { o = vCol; }
