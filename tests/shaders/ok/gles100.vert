#version 100
attribute vec2 position;
attribute vec4 diffuse;
varying lowp vec4 col_var;
uniform mat3 transform;
void main(void)
{
  col_var = diffuse;
  gl_Position = vec4(vec3(position, 1) * transform, 1.0);
}
