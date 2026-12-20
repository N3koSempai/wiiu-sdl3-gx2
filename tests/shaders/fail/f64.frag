#version 450
#extension GL_ARB_gpu_shader_fp64 : enable
layout(location = 0) out vec4 o;
void main() { double d = 1.0lf; o = vec4(float(d)); }
