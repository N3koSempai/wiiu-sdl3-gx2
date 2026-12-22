#version 430

uniform sampler2D SPIRV_Cross_CombinedstSPIRV_Cross_DummySampler;

layout(location = 0) out vec4 outColor;

void main()
{
    outColor = texelFetch(SPIRV_Cross_CombinedstSPIRV_Cross_DummySampler, ivec2(int(gl_FragCoord.x) / 16, 0), 0);
}

