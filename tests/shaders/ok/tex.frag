#version 450
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;
layout(set = 2, binding = 0) uniform sampler2D tex;
layout(set = 3, binding = 0) uniform Params { vec4 mul; float k; mat3 m; };
void main() { outColor = texture(tex, uv) * mul * k + vec4(m[1], 0.0); }
