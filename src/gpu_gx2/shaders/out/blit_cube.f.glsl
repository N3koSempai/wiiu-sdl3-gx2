#version 330
#ifdef GL_ARB_shading_language_420pack
#extension GL_ARB_shading_language_420pack : require
#endif

layout(binding = 0, std140) uniform Coord
{
    vec4 p;
} _33;

layout(binding = 0) uniform samplerCube tex0;

in vec2 vUV;
layout(location = 0) out vec4 outColor;

void main()
{
    float u = (vUV.x * 2.0) - 1.0;
    float v = (vUV.y * 2.0) - 1.0;
    int f = int(_33.p.x + 0.5);
    vec3 d;
    if (f == 0)
    {
        d = vec3(1.0, -v, -u);
    }
    else
    {
        if (f == 1)
        {
            d = vec3(-1.0, -v, u);
        }
        else
        {
            if (f == 2)
            {
                d = vec3(u, 1.0, v);
            }
            else
            {
                if (f == 3)
                {
                    d = vec3(u, -1.0, -v);
                }
                else
                {
                    if (f == 4)
                    {
                        d = vec3(u, -v, 1.0);
                    }
                    else
                    {
                        d = vec3(-u, -v, -1.0);
                    }
                }
            }
        }
    }
    outColor = texture(tex0, d);
}

