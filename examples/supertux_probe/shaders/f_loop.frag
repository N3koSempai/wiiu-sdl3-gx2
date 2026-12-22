#version 450
/* A loop whose trip count comes from a uniform, sampling a texture inside it (the shape of SuperTux's blur).
   red = average of the samples, green = iterations / 16. */
layout(location = 0) in vec2 vUV;
layout(location = 1) in vec4 vCol;
layout(location = 0) out vec4 o;
layout(set = 2, binding = 0) uniform sampler2D tex0;
layout(set = 3, binding = 0) uniform P { vec4 params; };
void main() {
    float taps = params.x;
    float sum = 0.0;
    float n = 0.0;
    for (float i = 0.0; i < taps; i += 1.0) {
        sum += texture(tex0, vUV).r;
        n += 1.0;
    }
    o = vec4(sum / taps, n / 16.0, 1.0, 1.0);
}
