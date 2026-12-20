#version 330
#ifdef GL_ARB_shading_language_420pack
#extension GL_ARB_shading_language_420pack : require
#endif

struct S
{
    float a;
    vec2 b;
};

layout(binding = 0, std140) uniform Probe
{
    float f0;
    vec3 v3;
    float f1;
    vec2 v2;
    float arr[3];
    vec2 arr2[2];
    mat3 m3;
    mat2 m2;
    int i0;
    uint u0;
    S s;
    vec4 tail;
} P;

layout(binding = 1, std140) uniform Second
{
    vec4 s2;
} B2;

layout(binding = 2, std140) uniform Big
{
    vec4 big[1024];
} B3;

in float vPatch;
layout(location = 0) out vec4 outColor;

bool near(float a, float b)
{
    return abs(a - b) < 0.00999999977648258209228515625;
}

bool near2(vec2 a, vec2 b)
{
    float param = a.x;
    float param_1 = b.x;
    bool _51 = near(param, param_1);
    bool _62;
    if (_51)
    {
        float param_2 = a.y;
        float param_3 = b.y;
        _62 = near(param_2, param_3);
    }
    else
    {
        _62 = _51;
    }
    return _62;
}

bool near3(vec3 a, vec3 b)
{
    vec2 param = a.xy;
    vec2 param_1 = b.xy;
    bool _71 = near2(param, param_1);
    bool _82;
    if (_71)
    {
        float param_2 = a.z;
        float param_3 = b.z;
        _82 = near(param_2, param_3);
    }
    else
    {
        _82 = _71;
    }
    return _82;
}

bool near4(vec4 a, vec4 b)
{
    vec3 param = a.xyz;
    vec3 param_1 = b.xyz;
    bool _91 = near3(param, param_1);
    bool _102;
    if (_91)
    {
        float param_2 = a.w;
        float param_3 = b.w;
        _102 = near(param_2, param_3);
    }
    else
    {
        _102 = _91;
    }
    return _102;
}

void main()
{
    int id = int(vPatch + 0.5);
    bool ok = false;
    if (id == 0)
    {
        float param = P.f0;
        float param_1 = 0.100000001490116119384765625;
        ok = near(param, param_1);
    }
    else
    {
        if (id == 1)
        {
            vec3 param_2 = P.v3;
            vec3 param_3 = vec3(0.20000000298023223876953125, 0.300000011920928955078125, 0.4000000059604644775390625);
            ok = near3(param_2, param_3);
        }
        else
        {
            if (id == 2)
            {
                float param_4 = P.f1;
                float param_5 = 0.5;
                ok = near(param_4, param_5);
            }
            else
            {
                if (id == 3)
                {
                    vec2 param_6 = P.v2;
                    vec2 param_7 = vec2(0.60000002384185791015625, 0.699999988079071044921875);
                    ok = near2(param_6, param_7);
                }
                else
                {
                    if (id == 4)
                    {
                        float param_8 = P.arr[0];
                        float param_9 = 0.1500000059604644775390625;
                        bool _190 = near(param_8, param_9);
                        bool _199;
                        if (_190)
                        {
                            float param_10 = P.arr[1];
                            float param_11 = 0.25;
                            _199 = near(param_10, param_11);
                        }
                        else
                        {
                            _199 = _190;
                        }
                        bool _208;
                        if (_199)
                        {
                            float param_12 = P.arr[2];
                            float param_13 = 0.3499999940395355224609375;
                            _208 = near(param_12, param_13);
                        }
                        else
                        {
                            _208 = _199;
                        }
                        ok = _208;
                    }
                    else
                    {
                        if (id == 5)
                        {
                            vec2 param_14 = P.arr2[0];
                            vec2 param_15 = vec2(0.449999988079071044921875, 0.550000011920928955078125);
                            bool _222 = near2(param_14, param_15);
                            bool _233;
                            if (_222)
                            {
                                vec2 param_16 = P.arr2[1];
                                vec2 param_17 = vec2(0.64999997615814208984375, 0.75);
                                _233 = near2(param_16, param_17);
                            }
                            else
                            {
                                _233 = _222;
                            }
                            ok = _233;
                        }
                        else
                        {
                            if (id == 6)
                            {
                                vec3 param_18 = P.m3[0];
                                vec3 param_19 = vec3(0.10999999940395355224609375, 0.119999997317790985107421875, 0.12999999523162841796875);
                                bool _248 = near3(param_18, param_19);
                                bool _260;
                                if (_248)
                                {
                                    vec3 param_20 = P.m3[1];
                                    vec3 param_21 = vec3(0.20999999344348907470703125, 0.2199999988079071044921875, 0.23000000417232513427734375);
                                    _260 = near3(param_20, param_21);
                                }
                                else
                                {
                                    _260 = _248;
                                }
                                bool _272;
                                if (_260)
                                {
                                    vec3 param_22 = P.m3[2];
                                    vec3 param_23 = vec3(0.310000002384185791015625, 0.319999992847442626953125, 0.3300000131130218505859375);
                                    _272 = near3(param_22, param_23);
                                }
                                else
                                {
                                    _272 = _260;
                                }
                                ok = _272;
                            }
                            else
                            {
                                if (id == 7)
                                {
                                    vec2 param_24 = P.m2[0];
                                    vec2 param_25 = vec2(0.4099999964237213134765625, 0.4199999868869781494140625);
                                    bool _286 = near2(param_24, param_25);
                                    bool _297;
                                    if (_286)
                                    {
                                        vec2 param_26 = P.m2[1];
                                        vec2 param_27 = vec2(0.5099999904632568359375, 0.519999980926513671875);
                                        _297 = near2(param_26, param_27);
                                    }
                                    else
                                    {
                                        _297 = _286;
                                    }
                                    ok = _297;
                                }
                                else
                                {
                                    if (id == 8)
                                    {
                                        bool _308 = P.i0 == (-7);
                                        bool _317;
                                        if (_308)
                                        {
                                            _317 = P.u0 == 9u;
                                        }
                                        else
                                        {
                                            _317 = _308;
                                        }
                                        ok = _317;
                                    }
                                    else
                                    {
                                        if (id == 9)
                                        {
                                            float param_28 = P.s.a;
                                            float param_29 = 0.810000002384185791015625;
                                            bool _329 = near(param_28, param_29);
                                            bool _340;
                                            if (_329)
                                            {
                                                vec2 param_30 = P.s.b;
                                                vec2 param_31 = vec2(0.819999992847442626953125, 0.829999983310699462890625);
                                                _340 = near2(param_30, param_31);
                                            }
                                            else
                                            {
                                                _340 = _329;
                                            }
                                            ok = _340;
                                        }
                                        else
                                        {
                                            if (id == 10)
                                            {
                                                vec4 param_32 = P.tail;
                                                vec4 param_33 = vec4(0.910000026226043701171875, 0.920000016689300537109375, 0.930000007152557373046875, 0.939999997615814208984375);
                                                ok = near4(param_32, param_33);
                                            }
                                            else
                                            {
                                                if (id == 11)
                                                {
                                                    vec4 param_34 = B2.s2;
                                                    vec4 param_35 = vec4(0.300000011920928955078125, 0.60000002384185791015625, 0.89999997615814208984375, 1.0);
                                                    ok = near4(param_34, param_35);
                                                }
                                                else
                                                {
                                                    if (id == 12)
                                                    {
                                                        vec4 param_36 = B3.big[1023];
                                                        vec4 param_37 = vec4(0.699999988079071044921875, 0.800000011920928955078125, 0.89999997615814208984375, 1.0);
                                                        bool _392 = near4(param_36, param_37);
                                                        bool _404;
                                                        if (_392)
                                                        {
                                                            vec4 param_38 = B3.big[0];
                                                            vec4 param_39 = vec4(0.119999997317790985107421875, 0.3400000035762786865234375, 0.560000002384185791015625, 0.7799999713897705078125);
                                                            _404 = near4(param_38, param_39);
                                                        }
                                                        else
                                                        {
                                                            _404 = _392;
                                                        }
                                                        ok = _404;
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    bvec4 _413 = bvec4(ok);
    outColor = vec4(_413.x ? vec4(0.0, 0.75, 0.0, 1.0).x : vec4(0.85000002384185791015625, 0.0, 0.0, 1.0).x, _413.y ? vec4(0.0, 0.75, 0.0, 1.0).y : vec4(0.85000002384185791015625, 0.0, 0.0, 1.0).y, _413.z ? vec4(0.0, 0.75, 0.0, 1.0).z : vec4(0.85000002384185791015625, 0.0, 0.0, 1.0).z, _413.w ? vec4(0.0, 0.75, 0.0, 1.0).w : vec4(0.85000002384185791015625, 0.0, 0.0, 1.0).w);
}

