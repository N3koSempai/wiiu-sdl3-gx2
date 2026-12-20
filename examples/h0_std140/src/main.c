/* h0_std140: ¿los layouts std140 de SPIR-V llegan bien con "invertir bytes por palabra de 32 bits"?
 * El shader de fragmento compara cada miembro con su valor esperado y pinta el recuadro:
 *   VERDE = el valor llegó donde debía.   ROJO = no llegó (offset, empaquetado o endianness mal).
 * Trece recuadros (los datos se escriben en los offsets std140 de la especificación):
 *   F0, VEC3, F1 (float tras vec3, offset 28), VEC2, ARR[3] float (stride 16), ARR2[2] vec2 (stride 16),
 *   MAT3 (columnas de 16 B), MAT2, INT/UINT (-7 y 9), STRUCT {float; vec2}, TAIL vec4,
 *   2ND UBO (segundo bloque en el mismo shader), UBO 16KB (vec4[1024], primero y último elemento).
 * Todos deberían salir VERDES. Cada rojo es un dato valioso para el driver: anota cuáles.
 */
#include "h0.h"
#include "stdchk_gsh.h"

#define NPATCH 13

static WHBGfxShaderGroup g_g;
static uint32_t g_off[3], g_size[3];
static void *g_ubo[3];
static float *g_vb;
static BOOL g_ok;
static char g_diag[3][96];

static uint32_t words[64];

static void setf(int off, float v) { memcpy(&words[off / 4], &v, 4); }
static void seti(int off, int32_t v) { memcpy(&words[off / 4], &v, 4); }
static void setu(int off, uint32_t v) { words[off / 4] = v; }

static void put_words(void *dst, const uint32_t *src, int n)
{
    uint32_t *d = (uint32_t *)dst;
    for (int i = 0; i < n; i++) {
        d[i] = __builtin_bswap32(src[i]);
    }
}

static BOOL setup(void)
{
    if (!h0_flat_init() || !h0_txt_init()) {
        return FALSE;
    }
    if (!WHBGfxLoadGFDShaderGroup(&g_g, 0, stdchk_gsh) ||
        !WHBGfxInitShaderAttribute(&g_g, "inPos", 0, 0, GX2_ATTRIB_FORMAT_FLOAT_32_32) ||
        !WHBGfxInitShaderAttribute(&g_g, "inPatch", 0, 8, GX2_ATTRIB_FORMAT_FLOAT_32) ||
        !WHBGfxInitFetchShader(&g_g)) {
        WHBLogPrintf("fallo: shader stdchk");
        return FALSE;
    }
    GX2PixelShader *ps = g_g.pixelShader;
    int found = 0;
    const char *names[3] = {"Probe", "Second", "Big"};
    for (uint32_t i = 0; i < ps->uniformBlockCount; i++) {
        for (int k = 0; k < 3; k++) {
            if (strcmp(ps->uniformBlocks[i].name, names[k]) == 0) {
                g_off[k] = ps->uniformBlocks[i].offset;
                g_size[k] = ps->uniformBlocks[i].size;
                snprintf(g_diag[k], sizeof(g_diag[k]), "PS BLOQUE %s: OFFSET=%u SIZE=%u", names[k],
                         (unsigned)g_off[k], (unsigned)g_size[k]);
                WHBLogPrintf("%s", g_diag[k]);
                found++;
            }
        }
    }
    if (found != 3) {
        WHBLogPrintf("fallo: faltan bloques (%d/3, count=%u)", found, (unsigned)ps->uniformBlockCount);
        snprintf(g_diag[0], sizeof(g_diag[0]), "FALLO: SOLO %d DE 3 BLOQUES (COUNT=%u)", found,
                 (unsigned)ps->uniformBlockCount);
        return FALSE;
    }

    /* Probe */
    memset(words, 0, sizeof(words));
    setf(0, 0.10f);
    setf(16, 0.20f); setf(20, 0.30f); setf(24, 0.40f);
    setf(28, 0.50f);
    setf(32, 0.60f); setf(36, 0.70f);
    setf(48, 0.15f); setf(64, 0.25f); setf(80, 0.35f);
    setf(96, 0.45f); setf(100, 0.55f); setf(112, 0.65f); setf(116, 0.75f);
    setf(128, 0.11f); setf(132, 0.12f); setf(136, 0.13f);
    setf(144, 0.21f); setf(148, 0.22f); setf(152, 0.23f);
    setf(160, 0.31f); setf(164, 0.32f); setf(168, 0.33f);
    setf(176, 0.41f); setf(180, 0.42f); setf(192, 0.51f); setf(196, 0.52f);
    seti(208, -7); setu(212, 9);
    setf(224, 0.81f); setf(232, 0.82f); setf(236, 0.83f);
    setf(240, 0.91f); setf(244, 0.92f); setf(248, 0.93f); setf(252, 0.94f);
    g_ubo[0] = h0_alloc(256, GX2_UNIFORM_BLOCK_ALIGNMENT);
    put_words(g_ubo[0], words, 64);
    h0_invalidate_uniforms(g_ubo[0], 256);

    /* Second */
    g_ubo[1] = h0_alloc(256, GX2_UNIFORM_BLOCK_ALIGNMENT);
    const float s2[4] = {0.30f, 0.60f, 0.90f, 1.00f};
    h0_put_swapped(g_ubo[1], s2, 4);
    h0_invalidate_uniforms(g_ubo[1], 256);

    /* Big: 1024 vec4 */
    g_ubo[2] = h0_alloc(16384, GX2_UNIFORM_BLOCK_ALIGNMENT);
    float *big = h0_alloc(16384, 64);
    for (int i = 0; i < 4096; i++) {
        big[i] = 0.5f;
    }
    big[0] = 0.12f; big[1] = 0.34f; big[2] = 0.56f; big[3] = 0.78f;
    big[4092] = 0.70f; big[4093] = 0.80f; big[4094] = 0.90f; big[4095] = 1.00f;
    h0_put_swapped(g_ubo[2], big, 4096);
    h0_invalidate_uniforms(g_ubo[2], 16384);

    /* recuadros */
    g_vb = h0_alloc(NPATCH * 6 * 3 * sizeof(float), GX2_VERTEX_BUFFER_ALIGNMENT);
    const float sw = H0_DW, sh = H0_DH;
    for (int i = 0; i < NPATCH; i++) {
        float px = 30.0f + 175.0f * (float)(i % 7), py = 110.0f + 250.0f * (float)(i / 7), s = 150.0f;
        float x0 = px / sw * 2 - 1, x1 = (px + s) / sw * 2 - 1, y0 = 1 - py / sh * 2, y1 = 1 - (py + s) / sh * 2;
        const float p[6][2] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y0}, {x1, y1}, {x0, y1}};
        for (int v = 0; v < 6; v++) {
            float *d = g_vb + ((size_t)i * 6 + (size_t)v) * 3;
            d[0] = p[v][0]; d[1] = p[v][1]; d[2] = (float)i;
        }
    }
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, g_vb, NPATCH * 6 * 3 * (uint32_t)sizeof(float));

    const char *lab[NPATCH] = {"F0", "VEC3", "F1 (28)", "VEC2", "ARR[3]", "ARR2[2]", "MAT3", "MAT2", "INT/UINT",
                               "STRUCT", "TAIL VEC4", "2ND UBO", "UBO 16KB"};
    h0_txt_clear();
    h0_txt_print(20, 14, 3, 1, 1, 0, "H0 STD140: TODOS DEBEN SER VERDES");
    h0_txt_print(20, 46, 2, 0.8f, 0.8f, 0.8f, "VERDE=OK  ROJO=EL VALOR NO LLEGO COMO SE ESPERABA");
    h0_txt_print(20, 74, 1, 0.7f, 0.7f, 0.7f, "%s", g_diag[0]);
    h0_txt_print(520, 74, 1, 0.7f, 0.7f, 0.7f, "%s", g_diag[1]);
    h0_txt_print(900, 74, 1, 0.7f, 0.7f, 0.7f, "%s", g_diag[2]);
    for (int i = 0; i < NPATCH; i++) {
        h0_txt_print(30.0f + 175.0f * (float)(i % 7), 110.0f + 250.0f * (float)(i / 7) + 160.0f, 2, 1, 1, 1, "%s", lab[i]);
    }
    h0_txt_upload();
    return TRUE;
}

static void draw_scene(BOOL tv)
{
    WHBGfxClearColor(0.20f, 0.20f, 0.24f, 1.0f);
    if (!g_ok) {
        WHBGfxClearColor(0.6f, 0.0f, 0.0f, 1.0f);
        if (tv) {
            h0_txt_clear();
            h0_txt_print(20, 20, 3, 1, 1, 1, "FALLO EN SETUP");
            h0_txt_print(20, 60, 2, 1, 1, 1, "%s", g_diag[0]);
            h0_txt_upload();
            h0_txt_draw();
        }
        return;
    }
    if (!tv) {
        return;
    }
    GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
    GX2SetFetchShader(&g_g.fetchShader);
    GX2SetVertexShader(g_g.vertexShader);
    GX2SetPixelShader(g_g.pixelShader);
    GX2SetAttribBuffer(0, NPATCH * 6 * 3 * (uint32_t)sizeof(float), 3 * sizeof(float), g_vb);
    GX2SetPixelUniformBlock(g_off[0], g_size[0] ? g_size[0] : 256, g_ubo[0]);
    GX2SetPixelUniformBlock(g_off[1], g_size[1] ? g_size[1] : 16, g_ubo[1]);
    GX2SetPixelUniformBlock(g_off[2], g_size[2] ? g_size[2] : 16384, g_ubo[2]);
    GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, NPATCH * 6, 0, 1);
    h0_txt_draw();
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    WHBProcInit();
    WHBLogUdpInit();
    WHBGfxInit();
    g_ok = setup();

    while (WHBProcIsRunning()) {
        WHBGfxBeginRender();
        WHBGfxBeginRenderTV();
        draw_scene(TRUE);
        WHBGfxFinishRenderTV();
        WHBGfxBeginRenderDRC();
        draw_scene(FALSE);
        WHBGfxFinishRenderDRC();
        WHBGfxFinishRender();
    }
    WHBGfxShutdown();
    WHBProcShutdown();
    return 0;
}
