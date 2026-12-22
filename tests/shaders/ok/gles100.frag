#version 100
precision mediump float;
uniform sampler2D tex0;
uniform float time;
varying vec4 col_var;
void main(void)
{
  gl_FragColor = col_var * texture2D(tex0, vec2(time));
}
