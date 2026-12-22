#version 430

void main()
{
    float x = (gl_VertexID == 1) ? 3.0 : (-1.0);
    float y = (gl_VertexID == 2) ? 3.0 : (-1.0);
    gl_Position = vec4(x, y, 0.5, 1.0);
    gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;
    gl_Position.y = -gl_Position.y;
}

