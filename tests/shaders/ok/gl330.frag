#version 330 core
uniform sampler2D tex0;
uniform sampler2D tex1;
uniform float time;
uniform bool use_second;
uniform int taps;
in vec2 uv_var;
in vec4 col_var;
out vec4 fragColor;
void main(void)
{
  vec4 c = col_var * texture(tex0, uv_var + vec2(time));
  if (use_second) {
    float sum = 0.0;
    for (float i = 0; i < float(taps); ++i)
      sum += texture(tex1, gl_FragCoord.xy / 64.0 + vec2(i)).r;
    c.rgb = mix(c.rgb, vec3(sum / float(taps)), 0.5);
  }
  fragColor = c;
}
