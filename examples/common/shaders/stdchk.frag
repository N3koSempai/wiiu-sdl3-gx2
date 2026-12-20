#version 450
// Autocomprobación de layouts std140: verde = el valor llegó donde debía, rojo = no.
layout(location = 0) in float vPatch;
layout(location = 0) out vec4 outColor;

struct S { float a; vec2 b; };

layout(set = 3, binding = 0, std140) uniform Probe {
    float f0;          // 0
    vec3  v3;          // 16
    float f1;          // 28 (se empaqueta tras el vec3)
    vec2  v2;          // 32
    float arr[3];      // 48, 64, 80 (stride 16)
    vec2  arr2[2];     // 96, 112
    mat3  m3;          // 128, 144, 160
    mat2  m2;          // 176, 192
    int   i0;          // 208
    uint  u0;          // 212
    S     s;           // 224 (a=224, b=232)
    vec4  tail;        // 240
} P;

layout(set = 3, binding = 1, std140) uniform Second { vec4 s2; } B2;
layout(set = 3, binding = 2, std140) uniform Big { vec4 big[1024]; } B3;

bool near(float a, float b) { return abs(a - b) < 0.01; }
bool near2(vec2 a, vec2 b) { return near(a.x, b.x) && near(a.y, b.y); }
bool near3(vec3 a, vec3 b) { return near2(a.xy, b.xy) && near(a.z, b.z); }
bool near4(vec4 a, vec4 b) { return near3(a.xyz, b.xyz) && near(a.w, b.w); }

void main() {
    int id = int(vPatch + 0.5);
    bool ok = false;
    if (id == 0) ok = near(P.f0, 0.10);
    else if (id == 1) ok = near3(P.v3, vec3(0.20, 0.30, 0.40));
    else if (id == 2) ok = near(P.f1, 0.50);
    else if (id == 3) ok = near2(P.v2, vec2(0.60, 0.70));
    else if (id == 4) ok = near(P.arr[0], 0.15) && near(P.arr[1], 0.25) && near(P.arr[2], 0.35);
    else if (id == 5) ok = near2(P.arr2[0], vec2(0.45, 0.55)) && near2(P.arr2[1], vec2(0.65, 0.75));
    else if (id == 6) ok = near3(P.m3[0], vec3(0.11, 0.12, 0.13)) && near3(P.m3[1], vec3(0.21, 0.22, 0.23)) &&
                           near3(P.m3[2], vec3(0.31, 0.32, 0.33));
    else if (id == 7) ok = near2(P.m2[0], vec2(0.41, 0.42)) && near2(P.m2[1], vec2(0.51, 0.52));
    else if (id == 8) ok = (P.i0 == -7) && (P.u0 == 9u);
    else if (id == 9) ok = near(P.s.a, 0.81) && near2(P.s.b, vec2(0.82, 0.83));
    else if (id == 10) ok = near4(P.tail, vec4(0.91, 0.92, 0.93, 0.94));
    else if (id == 11) ok = near4(B2.s2, vec4(0.30, 0.60, 0.90, 1.00));
    else if (id == 12) ok = near4(B3.big[1023], vec4(0.70, 0.80, 0.90, 1.00)) && near4(B3.big[0], vec4(0.12, 0.34, 0.56, 0.78));
    outColor = ok ? vec4(0.0, 0.75, 0.0, 1.0) : vec4(0.85, 0.0, 0.0, 1.0);
}
