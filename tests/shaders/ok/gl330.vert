#version 330 core
in vec2 position;
in vec2 texcoord;
in vec4 diffuse;
out vec2 uv_var;
out vec4 col_var;
uniform mat3 transform;
void main(void)
{
  uv_var = texcoord;
  col_var = diffuse;
  gl_Position = vec4(vec3(position, 1) * transform, 1.0);
}
