/* h0_draw: llamadas de dibujo y formatos de vértice. Seis celdas (TV):
 *   1) INDEXADO U16: cuadro con 4 colores: abajo-izq. ROJO, abajo-der. VERDE, arriba-der. AZUL,
 *      arriba-izq. AMARILLO.
 *   2) INDEXADO U32: lo mismo.
 *   3) INSTANCIAS con atributo POR INSTANCIA (offset vec2, divisor 1): 5 triángulos en fila (R,G,B).
 *   4) INSTANCIAS con gl_InstanceIndex en el shader (SPIRV-Cross lo emite como gl_InstanceID +
 *      uniform SPIRV_Cross_BaseInstance): deben verse 5 triángulos. Si se ve uno solo o todos
 *      apilados, el uniform suelto choca con el bloque del binding 0. Abajo se imprimen los bloques.
 *   5) COLOR UNORM8x4 (bytes R,G,B,A): triángulo rojo/verde/azul.
 *   6) PRIMITIVAS: cuadro amarillo (TRIANGLE_STRIP), dos líneas cian cruzadas (LINES), zigzag
 *      magenta (LINE_STRIP) y dos columnas de 4 puntos: BLANCOS (solo gl_PointSize=14 del shader; en
 *      hardware salen diminutos) y AMARILLOS (tras GX2SetPointSize(14,14): deben verse cuadrados de 14 px).
 */
#include "h0.h"
#include "multi_gsh.h"
#include "inst2_gsh.h"

#define NV 28

static WHBGfxShaderGroup g_gf, g_gi, g_gu, g_g2;
static uint32_t g_vs_off[4], g_ps_off[4];
static float g_pos[NV][2], g_col[NV][4];
static uint8_t g_col8[NV][4];
static float *b_pos, *b_col, *b_zero, *b_inst;
static uint8_t *b_col8;
static uint16_t *b_idx16;
static uint32_t *b_idx32;
static BOOL g_ok;
static char g_diag[4][160];

static void set_v(int i, float x, float y, float r, float g, float b)
{
    g_pos[i][0] = x; g_pos[i][1] = y;
    g_col[i][0] = r; g_col[i][1] = g; g_col[i][2] = b; g_col[i][3] = 1;
}

static BOOL load_group(WHBGfxShaderGroup *g, const void *gsh, BOOL has_offset, GX2AttribFormat colfmt,
                       BOOL offset_per_instance, int slot)
{
    if (!WHBGfxLoadGFDShaderGroup(g, 0, gsh) ||
        !WHBGfxInitShaderAttribute(g, "inPos", 0, 0, GX2_ATTRIB_FORMAT_FLOAT_32_32) ||
        !WHBGfxInitShaderAttribute(g, "inColor", 1, 0, colfmt)) {
        WHBLogPrintf("fallo: grupo %d", slot);
        return FALSE;
    }
    if (has_offset) {
        if (!WHBGfxInitShaderAttribute(g, "inOffset", 2, 0, GX2_ATTRIB_FORMAT_FLOAT_32_32)) {
            return FALSE;
        }
        if (offset_per_instance) {
            g->attributes[g->numAttributes - 1].type = GX2_ATTRIB_INDEX_PER_INSTANCE;
            g->attributes[g->numAttributes - 1].aluDivisor = 1;
        }
    }
    if (!WHBGfxInitFetchShader(g) || g->vertexShader->uniformBlockCount < 1 || g->pixelShader->uniformBlockCount < 1) {
        WHBLogPrintf("fallo: fetch/bloques grupo %d", slot);
        return FALSE;
    }
    g_vs_off[slot] = g->vertexShader->uniformBlocks[0].offset;
    g_ps_off[slot] = g->pixelShader->uniformBlocks[0].offset;

    GX2VertexShader *vs = g->vertexShader;
    int n = snprintf(g_diag[slot], sizeof(g_diag[slot]), "G%d VS BLOQUES=%u:", slot, (unsigned)vs->uniformBlockCount);
    for (uint32_t i = 0; i < vs->uniformBlockCount && i < 3 && n < (int)sizeof(g_diag[slot]) - 24; i++) {
        n += snprintf(g_diag[slot] + n, sizeof(g_diag[slot]) - (size_t)n, " %s(OFF=%u)", vs->uniformBlocks[i].name,
                      (unsigned)vs->uniformBlocks[i].offset);
    }
    WHBLogPrintf("%s", g_diag[slot]);
    return TRUE;
}

static BOOL setup(void)
{
    if (!h0_flat_init() || !h0_txt_init()) {
        return FALSE;
    }
    if (!load_group(&g_gf, multi_gsh, TRUE, GX2_ATTRIB_FORMAT_FLOAT_32_32_32_32, FALSE, 0) ||
        !load_group(&g_gi, multi_gsh, TRUE, GX2_ATTRIB_FORMAT_FLOAT_32_32_32_32, TRUE, 1) ||
        !load_group(&g_gu, multi_gsh, TRUE, GX2_ATTRIB_FORMAT_UNORM_8_8_8_8, FALSE, 2) ||
        !load_group(&g_g2, inst2_gsh, FALSE, GX2_ATTRIB_FORMAT_FLOAT_32_32_32_32, FALSE, 3)) {
        return FALSE;
    }

    /* geometría: 0-3 cuadro, 4-6 triángulo, 7-10 strip, 11-14 líneas, 15-19 line strip, 20-23 puntos */
    set_v(0, -0.6f, -0.6f, 1, 0, 0); set_v(1, 0.6f, -0.6f, 0, 1, 0);
    set_v(2, 0.6f, 0.6f, 0, 0, 1);   set_v(3, -0.6f, 0.6f, 1, 1, 0);
    set_v(4, -0.15f, -0.4f, 1, 0, 0); set_v(5, 0.15f, -0.4f, 0, 1, 0); set_v(6, 0.0f, 0.4f, 0, 0, 1);
    set_v(7, -0.9f, 0.4f, 1, 1, 0); set_v(8, -0.9f, -0.4f, 1, 1, 0);
    set_v(9, -0.5f, 0.4f, 1, 1, 0); set_v(10, -0.5f, -0.4f, 1, 1, 0);
    set_v(11, -0.3f, 0.4f, 0, 1, 1); set_v(12, 0.1f, -0.4f, 0, 1, 1);
    set_v(13, -0.3f, -0.4f, 0, 1, 1); set_v(14, 0.1f, 0.4f, 0, 1, 1);
    for (int i = 0; i < 5; i++) {
        set_v(15 + i, 0.25f + 0.1f * (float)i, (i & 1) ? -0.4f : 0.4f, 1, 0, 1);
    }
    for (int i = 0; i < 4; i++) {
        set_v(20 + i, 0.85f, 0.45f - 0.3f * (float)i, 1, 1, 1);       /* puntos A: solo gl_PointSize del shader */
        set_v(24 + i, 0.72f, 0.45f - 0.3f * (float)i, 1, 1, 0);       /* puntos B: tras GX2SetPointSize(14,14) */
    }
    for (int i = 0; i < NV; i++) {
        for (int c = 0; c < 4; c++) {
            g_col8[i][c] = (uint8_t)(g_col[i][c] * 255.0f + 0.5f);
        }
    }

    b_pos = h0_alloc(sizeof(g_pos), GX2_VERTEX_BUFFER_ALIGNMENT);
    b_col = h0_alloc(sizeof(g_col), GX2_VERTEX_BUFFER_ALIGNMENT);
    b_col8 = h0_alloc(sizeof(g_col8), GX2_VERTEX_BUFFER_ALIGNMENT);
    b_zero = h0_alloc(NV * 8, GX2_VERTEX_BUFFER_ALIGNMENT);
    b_inst = h0_alloc(5 * 8, GX2_VERTEX_BUFFER_ALIGNMENT);
    b_idx16 = h0_alloc(64, GX2_INDEX_BUFFER_ALIGNMENT);
    b_idx32 = h0_alloc(64, GX2_INDEX_BUFFER_ALIGNMENT);
    if (!b_pos || !b_col || !b_col8 || !b_zero || !b_inst || !b_idx16 || !b_idx32) {
        return FALSE;
    }
    memcpy(b_pos, g_pos, sizeof(g_pos));
    memcpy(b_col, g_col, sizeof(g_col));
    memcpy(b_col8, g_col8, sizeof(g_col8));
    for (int i = 0; i < 5; i++) {
        b_inst[i * 2] = -0.8f + 0.4f * (float)i;
        b_inst[i * 2 + 1] = 0.0f;
    }
    const uint16_t i16[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; i++) {
        b_idx16[i] = i16[i];
        b_idx32[i] = i16[i];
    }
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, b_pos, sizeof(g_pos));
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, b_col, sizeof(g_col));
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, b_col8, sizeof(g_col8));
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, b_zero, NV * 8);
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, b_inst, 5 * 8);
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, b_idx16, 64);
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, b_idx32, 64);

    /* texto */
    h0_txt_clear();
    h0_txt_print(10, 8, 3, 1, 1, 0, "H0 DIBUJO: INDEXADO / INSTANCIAS / FORMATOS (TV)");
    const char *lab[6][2] = {
        {"1 INDEXADO U16: R ABAJO-IZQ,", "G AB-DER, B AR-DER, Y AR-IZQ"},
        {"2 INDEXADO U32: IGUAL", ""},
        {"3 INSTANCIAS ATRIBUTO:", "5 TRIANGULOS RGB EN FILA"},
        {"4 gl_InstanceIndex:", "5 TRIANGULOS EN FILA SI FUNCIONA"},
        {"5 UNORM8X4: TRIANGULO RGB", ""},
        {"6 STRIP,LINEAS,ZIGZAG,PUNTOS", "BLANCO=SHADER AMAR=SETPOINTSIZE"},
    };
    for (int i = 0; i < 6; i++) {
        float x = 20.0f + 420.0f * (float)(i % 3), y = 70.0f + 290.0f * (float)(i / 3) + 215.0f;
        h0_txt_print(x, y, 2, 0.6f, 1, 0.6f, "%s", lab[i][0]);
        h0_txt_print(x, y + 20, 2, 0.6f, 1, 0.6f, "%s", lab[i][1]);
    }
    for (int i = 0; i < 4; i++) {
        h0_txt_print(10, 650.0f + 16.0f * (float)i, 1, 0.8f, 0.8f, 0.8f, "%s", g_diag[i]);
    }
    h0_txt_upload();
    return TRUE;
}

static void cell(int col, int row)
{
    float k = h0_k();
    float x = (20.0f + 420.0f * (float)col) * k, y = (70.0f + 290.0f * (float)row) * k, w = 400.0f * k, h = 210.0f * k;
    GX2SetViewport(x, y, w, h, 0.0f, 1.0f);
    GX2SetScissor((uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h);
}

static void use(WHBGfxShaderGroup *g, int slot, BOOL col8, BOOL with_offset, BOOL inst_offset)
{
    GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
    GX2SetFetchShader(&g->fetchShader);
    GX2SetVertexShader(g->vertexShader);
    GX2SetPixelShader(g->pixelShader);
    GX2SetAttribBuffer(0, sizeof(g_pos), 8, b_pos);
    if (col8) {
        GX2SetAttribBuffer(1, sizeof(g_col8), 4, b_col8);
    } else {
        GX2SetAttribBuffer(1, sizeof(g_col), 16, b_col);
    }
    if (with_offset) {
        if (inst_offset) {
            GX2SetAttribBuffer(2, 5 * 8, 8, b_inst);
        } else {
            GX2SetAttribBuffer(2, NV * 8, 8, b_zero);
        }
    }
    GX2SetVertexUniformBlock(g_vs_off[slot], 64, g_ident_mvp);
    GX2SetPixelUniformBlock(g_ps_off[slot], 16, g_white_tint);
}

static void draw_scene(BOOL tv)
{
    WHBGfxClearColor(0.20f, 0.20f, 0.24f, 1.0f);
    if (!g_ok) {
        WHBGfxClearColor(0.6f, 0.0f, 0.0f, 1.0f);
        return;
    }
    if (!tv) {
        return;
    }
    float sw, sh;
    h0_screen_size(&sw, &sh);

    cell(0, 0);
    use(&g_gf, 0, FALSE, TRUE, FALSE);
    GX2DrawIndexedEx(GX2_PRIMITIVE_MODE_TRIANGLES, 6, GX2_INDEX_TYPE_U16, b_idx16, 0, 1);

    cell(1, 0);
    use(&g_gf, 0, FALSE, TRUE, FALSE);
    GX2DrawIndexedEx(GX2_PRIMITIVE_MODE_TRIANGLES, 6, GX2_INDEX_TYPE_U32, b_idx32, 0, 1);

    cell(2, 0);
    use(&g_gi, 1, FALSE, TRUE, TRUE);
    GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 3, 4, 5);

    cell(0, 1);
    use(&g_g2, 3, FALSE, FALSE, FALSE);
    GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 3, 4, 5);

    cell(1, 1);
    use(&g_gu, 2, TRUE, TRUE, FALSE);
    GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 3, 4, 1);

    cell(2, 1);
    use(&g_gf, 0, FALSE, TRUE, FALSE);
    GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLE_STRIP, 4, 7, 1);
    GX2DrawEx(GX2_PRIMITIVE_MODE_LINES, 4, 11, 1);
    GX2DrawEx(GX2_PRIMITIVE_MODE_LINE_STRIP, 5, 15, 1);
    GX2DrawEx(GX2_PRIMITIVE_MODE_POINTS, 4, 20, 1);
    GX2SetPointSize(14.0f, 14.0f);
    GX2DrawEx(GX2_PRIMITIVE_MODE_POINTS, 4, 24, 1);
    GX2SetPointSize(1.0f, 1.0f);

    GX2SetViewport(0, 0, sw, sh, 0.0f, 1.0f);
    GX2SetScissor(0, 0, (uint32_t)sw, (uint32_t)sh);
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
