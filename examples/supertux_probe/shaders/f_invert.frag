#version 450
/* Reads a texture that was copied from a render target and inverts it (the shape of SuperTux's displacement pass). */
layout(location = 0) in vec2 vUV;
layout(location = 1) in vec4 vCol;
layout(location = 0) out vec4 o;
layout(set = 2, binding = 0) uniform sampler2D tex0;
void main() { vec4 c = texture(tex0, vUV); o = vec4(1.0 - c.rgb, 1.0); }
