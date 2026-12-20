#version 450
layout(location = 0) out vec4 o;
layout(set = 2, binding = 0, rgba8) uniform readonly image2D img;
void main() { o = imageLoad(img, ivec2(0)); }
