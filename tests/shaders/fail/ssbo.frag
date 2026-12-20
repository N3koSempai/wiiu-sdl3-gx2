#version 450
layout(location = 0) out vec4 o;
layout(set = 2, binding = 0) readonly buffer B { vec4 data[]; };
void main() { o = data[0]; }
