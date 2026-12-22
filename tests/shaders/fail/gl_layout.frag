#version 330 core
layout(location = 0) out vec4 fragColor;
uniform float t;
void main(void) { fragColor = vec4(t); }
