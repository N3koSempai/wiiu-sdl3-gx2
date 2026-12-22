#version 450
/* gl_FragCoord in a 64x64 target: red = x/64, green = y/64. The test checks which corner is y = 0. */
layout(location = 0) in vec2 vUV;
layout(location = 1) in vec4 vCol;
layout(location = 0) out vec4 o;
void main() { o = vec4(gl_FragCoord.x / 64.0, gl_FragCoord.y / 64.0, 0.0, 1.0); }
