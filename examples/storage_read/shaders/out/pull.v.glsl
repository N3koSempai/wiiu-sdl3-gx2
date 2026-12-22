#version 430

layout(binding = 0, std430) readonly buffer Verts
{
    float v[];
} _24;

void main()
{
    int i = gl_VertexID;
    gl_Position = vec4(_24.v[2 * i], _24.v[(2 * i) + 1], 0.5, 1.0);
    gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;
    gl_Position.y = -gl_Position.y;
}

