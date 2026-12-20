/* h0_state: convenciones y estados de GX2 que necesita un driver SDL_gpu. Diez celdas (TV).
 * Se usa un depth buffer PROPIO D24_S8 (el de WHB es FLOAT_R32, sin stencil).
 *   1) ORIENTACION Y: vértice azul en y=+0.8. ¿ARRIBA (estilo GL) o ABAJO (estilo Vulkan)?
 *   2) RANGO Z DE CLIP: cinco barras con z = -1.5, -0.5, 0.0, 0.5, 1.5 (w=1), sin depth test.
 *      Rojo, naranja, amarillo, verde, azul. Se ven las que están DENTRO del clip.
 *      GL (-1..1): naranja, amarillo y verde.  Vulkan (0..1): amarillo y verde.
 *   3) DEPTH LESS: rojo z=0.3 y verde z=0.6, rojo antes. En el solape gana ROJO.
 *      Abajo, depth WRITE apagado: en el solape gana VERDE.
 *   4) STENCIL: cuadro azul que escribe stencil=1; luego cuadro amarillo grande con EQUAL 1.
 *      Esperado: cuadrado AMARILLO pequeño. Llena toda la celda: stencil ignorado.
 *   5) BLEND: arriba, rojo + verde alfa 0.5: solape olivo. Abajo, aditivo ONE/ONE: solape MAGENTA.
 *   6) CULL BACK (front=CCW): solo VERDE.   7) CULL FRONT: solo ROJO.   8) SIN CULL: los dos.
 *   9) Y con banderas SPIRV-Cross (--flip-vert-y --fixup-clipspace): azul ABAJO = convención Vulkan.
 *  10) Z con esas banderas, barras z = -0.5, 0.25, 0.5, 0.75, 1.5: se ven 3 (la 1ª y la última recortadas).
 */
#include <coreinit/memdefaultheap.h>

#include "h0.h"
#include "flat3_gsh.h"
#include "flat3vk_gsh.h"

typedef struct { float x, y, z, r, g, b; } V3;
#define MAXV 256

static WHBGfxShaderGroup g_g3, g_g3vk;
static uint32_t g_vs_off, g_ps_off, g_vs_offvk, g_ps_offvk;
static GX2DepthBuffer g_depth;
static BOOL g_own_depth;
static V3 *g_v;
static uint32_t g_nv;
static void *g_tint_half;
static BOOL g_ok;
static uint32_t g_depth_fmt;

/* índices de vértices de cada figura */
static uint32_t i_y, i_zbar[5], i_zbarvk[5], i_dA, i_dB, i_dA2, i_dB2, i_stA, i_stB, i_blR, i_blG, i_adR, i_adB, i_cull;

static uint32_t add_tri(float x0, float y0, float x1, float y1, float x2, float y2, float z, float r, float g, float b)
{
    uint32_t i = g_nv;
    g_v[g_nv++] = (V3){x0, y0, z, r, g, b};
    g_v[g_nv++] = (V3){x1, y1, z, r, g, b};
    g_v[g_nv++] = (V3){x2, y2, z, r, g, b};
    return i;
}

static uint32_t add_quad(float x0, float y0, float x1, float y1, float z, float r, float g, float b)
{
    uint32_t i = add_tri(x0, y1, x1, y1, x1, y0, z, r, g, b);   /* (x0,y1) (x1,y1) (x1,y0) */
    add_tri(x0, y1, x1, y0, x0, y0, z, r, g, b);
    return i;
}

static BOOL setup(void)
{
    if (!h0_flat_init() || !h0_txt_init()) {
        return FALSE;
    }
    if (!WHBGfxLoadGFDShaderGroup(&g_g3, 0, flat3_gsh) ||
        !WHBGfxInitShaderAttribute(&g_g3, "inPos", 0, 0, GX2_ATTRIB_FORMAT_FLOAT_32_32_32) ||
        !WHBGfxInitShaderAttribute(&g_g3, "inColor", 0, 12, GX2_ATTRIB_FORMAT_FLOAT_32_32_32) ||
        !WHBGfxInitFetchShader(&g_g3) || g_g3.vertexShader->uniformBlockCount < 1 ||
        g_g3.pixelShader->uniformBlockCount < 1) {
        WHBLogPrintf("fallo: shader flat3");
        return FALSE;
    }
    g_vs_off = g_g3.vertexShader->uniformBlocks[0].offset;
    g_ps_off = g_g3.pixelShader->uniformBlocks[0].offset;
    if (!WHBGfxLoadGFDShaderGroup(&g_g3vk, 0, flat3vk_gsh) ||
        !WHBGfxInitShaderAttribute(&g_g3vk, "inPos", 0, 0, GX2_ATTRIB_FORMAT_FLOAT_32_32_32) ||
        !WHBGfxInitShaderAttribute(&g_g3vk, "inColor", 0, 12, GX2_ATTRIB_FORMAT_FLOAT_32_32_32) ||
        !WHBGfxInitFetchShader(&g_g3vk) || g_g3vk.vertexShader->uniformBlockCount < 1 ||
        g_g3vk.pixelShader->uniformBlockCount < 1) {
        WHBLogPrintf("fallo: shader flat3vk");
        return FALSE;
    }
    g_vs_offvk = g_g3vk.vertexShader->uniformBlocks[0].offset;
    g_ps_offvk = g_g3vk.pixelShader->uniformBlocks[0].offset;

    /* depth buffer propio D24_S8 del tamaño de la TV */
    {
        GX2ColorBuffer *tvcb = WHBGfxGetTVColourBuffer();
        memset(&g_depth, 0, sizeof(g_depth));
        g_depth.surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
        g_depth.surface.width = tvcb->surface.width;
        g_depth.surface.height = tvcb->surface.height;
        g_depth.surface.depth = 1;
        g_depth.surface.mipLevels = 1;
        g_depth.surface.format = GX2_SURFACE_FORMAT_FLOAT_D24_S8;
        g_depth.surface.aa = GX2_AA_MODE1X;
        g_depth.surface.use = GX2_SURFACE_USE_DEPTH_BUFFER;
        g_depth.surface.tileMode = GX2_TILE_MODE_DEFAULT;
        GX2CalcSurfaceSizeAndAlignment(&g_depth.surface);
        g_depth.viewMip = 0;
        g_depth.viewFirstSlice = 0;
        g_depth.viewNumSlices = 1;
        g_depth.depthClear = 1.0f;
        g_depth.stencilClear = 0;
        g_depth.surface.image = h0_alloc(g_depth.surface.imageSize, (int32_t)g_depth.surface.alignment);
        if (g_depth.surface.image) {
            GX2InitDepthBufferRegs(&g_depth);
            g_own_depth = TRUE;
        }
        WHBLogPrintf("depth propio: ok=%d size=%u", g_own_depth, (unsigned)g_depth.surface.imageSize);
    }

    g_v = h0_alloc(MAXV * sizeof(V3), GX2_VERTEX_BUFFER_ALIGNMENT);
    g_tint_half = h0_alloc(256, GX2_UNIFORM_BLOCK_ALIGNMENT);
    if (!g_v || !g_tint_half) {
        return FALSE;
    }
    const float half[4] = {1, 1, 1, 0.5f};
    h0_put_swapped(g_tint_half, half, 4);
    h0_invalidate_uniforms(g_tint_half, 256);

    /* 1) orientación Y */
    i_y = add_tri(-0.8f, -0.8f, 0.8f, -0.8f, 0.0f, 0.8f, 0, 1, 0, 0);
    g_v[i_y + 1].r = 0; g_v[i_y + 1].g = 1; g_v[i_y + 1].b = 0;
    g_v[i_y + 2].r = 0; g_v[i_y + 2].g = 0; g_v[i_y + 2].b = 1;
    /* 2) barras de rango Z */
    const float zs[5] = {-1.5f, -0.5f, 0.0f, 0.5f, 1.5f};
    const float cs[5][3] = {{1, 0, 0}, {1, 0.5f, 0}, {1, 1, 0}, {0, 1, 0}, {0, 0.4f, 1}};
    for (int i = 0; i < 5; i++) {
        float cx = -0.8f + 0.4f * (float)i;
        i_zbar[i] = add_quad(cx - 0.15f, -0.7f, cx + 0.15f, 0.7f, zs[i], cs[i][0], cs[i][1], cs[i][2]);
    }
    const float zvk[5] = {-0.5f, 0.25f, 0.5f, 0.75f, 1.5f};
    for (int i = 0; i < 5; i++) {
        float cx = -0.8f + 0.4f * (float)i;
        i_zbarvk[i] = add_quad(cx - 0.15f, -0.7f, cx + 0.15f, 0.7f, zvk[i], cs[i][0], cs[i][1], cs[i][2]);
    }
    /* 3) depth */
    i_dA = add_quad(-0.7f, 0.05f, 0.3f, 0.9f, 0.3f, 1, 0, 0);
    i_dB = add_quad(-0.3f, 0.05f, 0.7f, 0.9f, 0.6f, 0, 1, 0);
    i_dA2 = add_quad(-0.7f, -0.9f, 0.3f, -0.05f, 0.3f, 1, 0, 0);
    i_dB2 = add_quad(-0.3f, -0.9f, 0.7f, -0.05f, 0.6f, 0, 1, 0);
    /* 4) stencil */
    i_stA = add_quad(-0.4f, -0.4f, 0.4f, 0.4f, 0.5f, 0, 0.3f, 1);
    i_stB = add_quad(-0.95f, -0.95f, 0.95f, 0.95f, 0.5f, 1, 1, 0);
    /* 5) blend */
    i_blR = add_quad(-0.8f, 0.05f, 0.2f, 0.9f, 0.5f, 1, 0, 0);
    i_blG = add_quad(-0.2f, 0.05f, 0.8f, 0.9f, 0.5f, 0, 1, 0);
    i_adR = add_quad(-0.8f, -0.9f, 0.2f, -0.05f, 0.5f, 0.6f, 0, 0);
    i_adB = add_quad(-0.2f, -0.9f, 0.8f, -0.05f, 0.5f, 0, 0, 0.6f);
    /* 6-8) cull: CCW verde a la izquierda, CW rojo a la derecha */
    i_cull = add_tri(-0.5f, 0.7f, -0.9f, -0.7f, -0.1f, -0.7f, 0.5f, 0, 1, 0);    /* CCW (y arriba) */
    add_tri(0.5f, 0.7f, 0.1f, -0.7f, 0.9f, -0.7f, 0.5f, 1, 0, 0);                 /* orden invertido: CW */
    g_v[i_cull + 3].x = 0.5f; g_v[i_cull + 3].y = 0.7f;
    g_v[i_cull + 4].x = 0.9f; g_v[i_cull + 4].y = -0.7f;
    g_v[i_cull + 5].x = 0.1f; g_v[i_cull + 5].y = -0.7f;
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, g_v, g_nv * (uint32_t)sizeof(V3));

    g_depth_fmt = (uint32_t)WHBGfxGetTVDepthBuffer()->surface.format;
    uint32_t own_fmt = (uint32_t)g_depth.surface.format;

    /* etiquetas */
    h0_txt_clear();
    h0_txt_print(10, 8, 3, 1, 1, 0, "H0 ESTADOS GX2 (VER TV)");
    h0_txt_print(10, 38, 2, 0.7f, 0.7f, 0.7f, "DEPTH WHB=0X%X  DEPTH PROPIO=0X%X (OK=%d, D24S8=0X811)  VS_BLOCKS=%u PS_BLOCKS=%u",
                 (unsigned)g_depth_fmt, (unsigned)own_fmt, g_own_depth, (unsigned)g_g3.vertexShader->uniformBlockCount,
                 (unsigned)g_g3.pixelShader->uniformBlockCount);
    const char *lab[10][2] = {
        {"1 Y: AZUL ARRIBA=GL", "ABAJO=VULKAN"},
        {"2 Z CLIP: GL=3 BARRAS", "VULKAN=2 (AMA,VERDE)"},
        {"3 DEPTH: ARRIBA ROJO", "ABAJO(NO WRITE) VERDE"},
        {"4 STENCIL: CUADRO", "AMARILLO PEQUENO"},
        {"5 BLEND: ARRIBA OLIVO", "ABAJO MAGENTA"},
        {"6 CULL BACK: SOLO", "VERDE"},
        {"7 CULL FRONT: SOLO", "ROJO"},
        {"8 SIN CULL: LOS DOS", ""},
        {"9 Y CON FLAGS VK:", "AZUL ABAJO = OK"},
        {"10 Z CON FLAGS VK:", "3 BARRAS = OK"},
    };
    for (int i = 0; i < 10; i++) {
        float x = 10.0f + 250.0f * (float)(i % 5), y = 70.0f + 320.0f * (float)(i / 5) + 248.0f;
        h0_txt_print(x, y, 2, 0.6f, 1, 0.6f, "%s", lab[i][0]);
        h0_txt_print(x, y + 20, 2, 0.6f, 1, 0.6f, "%s", lab[i][1]);
    }
    h0_txt_upload();
    return TRUE;
}

static void states_default(void)
{
    GX2SetDepthStencilControl(FALSE, FALSE, GX2_COMPARE_FUNC_ALWAYS, FALSE, FALSE, GX2_COMPARE_FUNC_ALWAYS,
                              GX2_STENCIL_FUNCTION_KEEP, GX2_STENCIL_FUNCTION_KEEP, GX2_STENCIL_FUNCTION_KEEP,
                              GX2_COMPARE_FUNC_ALWAYS, GX2_STENCIL_FUNCTION_KEEP, GX2_STENCIL_FUNCTION_KEEP,
                              GX2_STENCIL_FUNCTION_KEEP);
    GX2SetColorControl(GX2_LOGIC_OP_COPY, 0x00, FALSE, TRUE);
    GX2SetCullOnlyControl(GX2_FRONT_FACE_CCW, FALSE, FALSE);
}

static void tri(uint32_t first, uint32_t n) { GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, n, first, 1); }

static void cell_begin(int col, int row, float *w, float *h)
{
    float k = h0_k();
    float x = (10.0f + 250.0f * (float)col) * k, y = (70.0f + 320.0f * (float)row) * k;
    *w = 240.0f * k; *h = 240.0f * k;
    GX2SetViewport(x, y, *w, *h, 0.0f, 1.0f);
    GX2SetScissor((uint32_t)x, (uint32_t)y, (uint32_t)*w, (uint32_t)*h);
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
    GX2DepthBuffer *db = g_own_depth ? &g_depth : WHBGfxGetTVDepthBuffer();
    GX2ClearDepthStencilEx(db, 1.0f, 0, GX2_CLEAR_FLAGS_BOTH);
    GX2SetContextState(WHBGfxGetTVContextState());
    GX2SetDepthBuffer(db);

    float sw, sh, cw, ch;
    h0_screen_size(&sw, &sh);

    GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
    GX2SetFetchShader(&g_g3.fetchShader);
    GX2SetVertexShader(g_g3.vertexShader);
    GX2SetPixelShader(g_g3.pixelShader);
    GX2SetAttribBuffer(0, g_nv * (uint32_t)sizeof(V3), sizeof(V3), g_v);
    GX2SetVertexUniformBlock(g_vs_off, 64, g_ident_mvp);
    GX2SetPixelUniformBlock(g_ps_off, 16, g_white_tint);
    states_default();

    /* 1 */
    cell_begin(0, 0, &cw, &ch);
    tri(i_y, 3);

    /* 2 */
    cell_begin(1, 0, &cw, &ch);
    for (int i = 0; i < 5; i++) {
        tri(i_zbar[i], 6);
    }

    /* 3 */
    cell_begin(2, 0, &cw, &ch);
    GX2SetDepthOnlyControl(TRUE, TRUE, GX2_COMPARE_FUNC_LESS);
    tri(i_dA, 6);
    tri(i_dB, 6);
    GX2SetDepthOnlyControl(TRUE, FALSE, GX2_COMPARE_FUNC_LESS);
    tri(i_dA2, 6);   /* sin escribir depth */
    tri(i_dB2, 6);
    states_default();

    /* 4 */
    cell_begin(3, 0, &cw, &ch);
    GX2SetStencilMask(0xFF, 0xFF, 1, 0xFF, 0xFF, 1);
    GX2SetDepthStencilControl(TRUE, FALSE, GX2_COMPARE_FUNC_ALWAYS, TRUE, FALSE, GX2_COMPARE_FUNC_ALWAYS,
                              GX2_STENCIL_FUNCTION_REPLACE, GX2_STENCIL_FUNCTION_REPLACE, GX2_STENCIL_FUNCTION_REPLACE,
                              GX2_COMPARE_FUNC_ALWAYS, GX2_STENCIL_FUNCTION_REPLACE, GX2_STENCIL_FUNCTION_REPLACE,
                              GX2_STENCIL_FUNCTION_REPLACE);
    tri(i_stA, 6);
    GX2SetDepthStencilControl(TRUE, FALSE, GX2_COMPARE_FUNC_ALWAYS, TRUE, FALSE, GX2_COMPARE_FUNC_EQUAL,
                              GX2_STENCIL_FUNCTION_KEEP, GX2_STENCIL_FUNCTION_KEEP, GX2_STENCIL_FUNCTION_KEEP,
                              GX2_COMPARE_FUNC_EQUAL, GX2_STENCIL_FUNCTION_KEEP, GX2_STENCIL_FUNCTION_KEEP,
                              GX2_STENCIL_FUNCTION_KEEP);
    tri(i_stB, 6);
    states_default();

    /* 5 */
    cell_begin(4, 0, &cw, &ch);
    tri(i_blR, 6);
    GX2SetColorControl(GX2_LOGIC_OP_COPY, 0x01, FALSE, TRUE);
    GX2SetBlendControl(GX2_RENDER_TARGET_0, GX2_BLEND_MODE_SRC_ALPHA, GX2_BLEND_MODE_INV_SRC_ALPHA,
                       GX2_BLEND_COMBINE_MODE_ADD, TRUE, GX2_BLEND_MODE_SRC_ALPHA, GX2_BLEND_MODE_INV_SRC_ALPHA,
                       GX2_BLEND_COMBINE_MODE_ADD);
    GX2SetPixelUniformBlock(g_ps_off, 16, g_tint_half);
    tri(i_blG, 6);
    GX2SetPixelUniformBlock(g_ps_off, 16, g_white_tint);
    GX2SetColorControl(GX2_LOGIC_OP_COPY, 0x00, FALSE, TRUE);
    tri(i_adR, 6);
    GX2SetColorControl(GX2_LOGIC_OP_COPY, 0x01, FALSE, TRUE);
    GX2SetBlendControl(GX2_RENDER_TARGET_0, GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ONE, GX2_BLEND_COMBINE_MODE_ADD, TRUE,
                       GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ONE, GX2_BLEND_COMBINE_MODE_ADD);
    tri(i_adB, 6);
    states_default();

    /* 6, 7, 8 */
    cell_begin(0, 1, &cw, &ch);
    GX2SetCullOnlyControl(GX2_FRONT_FACE_CCW, FALSE, TRUE);
    tri(i_cull, 6);
    cell_begin(1, 1, &cw, &ch);
    GX2SetCullOnlyControl(GX2_FRONT_FACE_CCW, TRUE, FALSE);
    tri(i_cull, 6);
    cell_begin(2, 1, &cw, &ch);
    GX2SetCullOnlyControl(GX2_FRONT_FACE_CCW, FALSE, FALSE);
    tri(i_cull, 6);

    /* 9 y 10: shader con banderas Vulkan (flip Y + fixup clipspace) */
    GX2SetFetchShader(&g_g3vk.fetchShader);
    GX2SetVertexShader(g_g3vk.vertexShader);
    GX2SetPixelShader(g_g3vk.pixelShader);
    GX2SetVertexUniformBlock(g_vs_offvk, 64, g_ident_mvp);
    GX2SetPixelUniformBlock(g_ps_offvk, 16, g_white_tint);
    states_default();
    cell_begin(3, 1, &cw, &ch);
    tri(i_y, 3);
    cell_begin(4, 1, &cw, &ch);
    for (int i = 0; i < 5; i++) {
        tri(i_zbarvk[i], 6);
    }

    /* texto */
    states_default();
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
