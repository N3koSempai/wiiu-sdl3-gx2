/* h0_mem1: render target en MEM1 (H3) + muestreo a pantalla. Una sola fuente, CUATRO apps (variantes):
 *   h0_mem1_a  (H0_VARIANT=1): SOLO DIAGNOSTICO. Sin render targets: solo texto con tamaños y estado de MEM1/MEM2.
 *   h0_mem1_b  (H0_VARIANT=2): target de 512x512 solo en MEM2 (referencia).
 *   h0_mem1_c  (H0_VARIANT=3): target de 512x512 solo en MEM1 (reservado ANTES de WHBGfxInit, que se queda con el heap).
 *   h0_mem1_d  (H0_VARIANT=4): los dos a la vez (MEM1 a la izquierda, MEM2 a la derecha).
 * Cada target se rellena con fondo azul oscuro + triángulo RGB y se muestrea como textura sobre la TV.
 * Si una variante deja la pantalla en gris/sin texto, ese es el paso que rompe (A < B < C < D).
 * Muestra: tamaños de color/depth a 1080p y 720p, MEM1 libre, direcciones (MEM1 = 0xF4000000..0xF5FFFFFF).
 */
#include <coreinit/memfrmheap.h>
#include <coreinit/memory.h>
#include <coreinit/memheap.h>

#include "h0.h"
#include "tex_gsh.h"

#ifndef H0_VARIANT
#define H0_VARIANT 4
#endif
#define USE_MEM2 (H0_VARIANT == 2 || H0_VARIANT == 4)
#define USE_MEM1 (H0_VARIANT == 3 || H0_VARIANT == 4)

#define RT_W 512
#define RT_H 512

static WHBGfxShaderGroup g_tex;
static uint32_t g_tex_vs_off, g_tex_ps_off, g_sampler_loc;
static GX2Sampler g_samp;
static float *g_quad;
static float *g_tri;
static void *g_mvp[2];

static GX2ColorBuffer g_rt[2];   /* 0 = MEM1, 1 = MEM2 */
static GX2Texture g_rt_tex[2];
static BOOL g_rt_ok[2];
static BOOL g_rt_used[2];
static BOOL g_ok;

static uint32_t g_free_before, g_free_after, g_free_boot;
static uint32_t g_sz_color_1080, g_sz_depth_1080, g_sz_color_720, g_sz_depth_720;
static void *g_rt_addr[2];
static void *g_mem1_block;
static uint32_t g_mem1_block_size, g_free_pre;
static char g_diag[8][140];
static uint32_t g_rt_align;
static char g_rb[2][140];
static int g_frame;
static GX2DepthBuffer g_rt_depth;
static BOOL g_rt_depth_ok;

static uint32_t surface_size(int w, int h, GX2SurfaceFormat fmt, GX2SurfaceUse use, uint32_t *align)
{
    GX2Surface s;
    memset(&s, 0, sizeof(s));
    s.dim = GX2_SURFACE_DIM_TEXTURE_2D;
    s.width = (uint32_t)w;
    s.height = (uint32_t)h;
    s.depth = 1;
    s.mipLevels = 1;
    s.format = fmt;
    s.aa = GX2_AA_MODE1X;
    s.use = use;
    s.tileMode = GX2_TILE_MODE_DEFAULT;
    GX2CalcSurfaceSizeAndAlignment(&s);
    if (align) {
        *align = s.alignment;
    }
    return s.imageSize;
}

static BOOL make_rt(int idx, BOOL mem1)
{
    GX2ColorBuffer *cb = &g_rt[idx];
    memset(cb, 0, sizeof(*cb));
    cb->surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
    cb->surface.width = RT_W;
    cb->surface.height = RT_H;
    cb->surface.depth = 1;
    cb->surface.mipLevels = 1;
    cb->surface.format = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
    cb->surface.aa = GX2_AA_MODE1X;
    cb->surface.use = (GX2SurfaceUse)(GX2_SURFACE_USE_TEXTURE | GX2_SURFACE_USE_COLOR_BUFFER);
    cb->surface.tileMode = GX2_TILE_MODE_DEFAULT;
    GX2CalcSurfaceSizeAndAlignment(&cb->surface);
    cb->viewMip = 0;
    cb->viewFirstSlice = 0;
    cb->viewNumSlices = 1;

    void *mem;
    if (mem1) {
        /* WHBGfxInit se queda con todo el heap de MEM1: el bloque se reservó ANTES (en main). */
        if (g_mem1_block && cb->surface.imageSize <= g_mem1_block_size &&
            ((uintptr_t)g_mem1_block % cb->surface.alignment) == 0) {
            mem = g_mem1_block;
        } else {
            MEMHeapHandle h = MEMGetBaseHeapHandle(MEM_BASE_HEAP_MEM1);
            mem = MEMAllocFromFrmHeapEx(h, cb->surface.imageSize, (int)cb->surface.alignment);
        }
    } else {
        mem = h0_alloc(cb->surface.imageSize, (int32_t)cb->surface.alignment);
    }
    WHBLogPrintf("RT %d (%s): size=%u align=%u addr=%p", idx, mem1 ? "MEM1" : "MEM2",
                 (unsigned)cb->surface.imageSize, (unsigned)cb->surface.alignment, mem);
    if (idx == 0) {
        g_rt_align = cb->surface.alignment;
    }
    if (!mem) {
        return FALSE;
    }
    cb->surface.image = mem;
    g_rt_addr[idx] = mem;
    GX2InitColorBufferRegs(cb);

    /* vista como textura del mismo surface */
    memset(&g_rt_tex[idx], 0, sizeof(g_rt_tex[idx]));
    g_rt_tex[idx].surface = cb->surface;
    g_rt_tex[idx].viewFirstMip = 0;
    g_rt_tex[idx].viewNumMips = 1;
    g_rt_tex[idx].viewFirstSlice = 0;
    g_rt_tex[idx].viewNumSlices = 1;
    g_rt_tex[idx].compMap = GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_G, GX2_SQ_SEL_B, GX2_SQ_SEL_A);
    GX2InitTextureRegs(&g_rt_tex[idx]);
    return TRUE;
}

static void readback(int i)
{
    /* Lectura por CPU del target ya renderizado: distingue "no se renderiza" de "no se muestrea". */
    GX2DrawDone();
    uint32_t *w = (uint32_t *)g_rt[i].surface.image;
    uint32_t n = g_rt[i].surface.imageSize / 4;
    DCInvalidateRange(w, g_rt[i].surface.imageSize);
    uint32_t zeros = 0, clr = 0, other = 0;
    for (uint32_t k = 0; k < n; k++) {
        if (w[k] == 0) zeros++;
        else if (w[k] == 0x0D0D40FFu) clr++;
        else other++;
    }
    snprintf(g_rb[i], sizeof(g_rb[i]), "RB %s: PALABRAS=%u CERO=%u FONDO=%u OTRAS(TRIANGULO)=%u W0=%08X",
             i == 0 ? "MEM1" : "MEM2", (unsigned)n, (unsigned)zeros, (unsigned)clr, (unsigned)other, (unsigned)w[0]);
}

static void build_text(void)
{
    #define MIB(x) ((double)(x) / (1024.0 * 1024.0))
    h0_txt_clear();
    {
        const char *vn[4] = {"A: SOLO DIAGNOSTICO (SIN TARGETS)", "B: TARGET SOLO EN MEM2", "C: TARGET SOLO EN MEM1",
                             "D: TARGETS EN MEM1 Y MEM2"};
        h0_txt_print(20, 14, 3, 1, 1, 0, "H0 MEM1 VARIANTE %s", vn[H0_VARIANT - 1]);
    }
    h0_txt_print(20, 46, 2, 0.8f, 0.8f, 0.8f, "CUADROS (512X512): FONDO AZUL OSCURO Y TRIANGULO RGB. SI HAY DOS, DEBEN VERSE IGUAL");
    h0_txt_print(20, 400, 2, 1, 1, 1, "SUPERFICIES (TILE DEFAULT):");
    h0_txt_print(20, 424, 2, 0.6f, 1, 0.6f, "1080P COLOR RGBA8=%u B (%.2f MIB)  DEPTH D24S8=%u B (%.2f MIB)  TOTAL %.2f MIB",
                 (unsigned)g_sz_color_1080, MIB(g_sz_color_1080), (unsigned)g_sz_depth_1080, MIB(g_sz_depth_1080),
                 MIB(g_sz_color_1080 + g_sz_depth_1080));
    h0_txt_print(20, 448, 2, 0.6f, 1, 0.6f, "720P  COLOR RGBA8=%u B (%.2f MIB)  DEPTH D24S8=%u B (%.2f MIB)  TOTAL %.2f MIB",
                 (unsigned)g_sz_color_720, MIB(g_sz_color_720), (unsigned)g_sz_depth_720, MIB(g_sz_depth_720),
                 MIB(g_sz_color_720 + g_sz_depth_720));
    h0_txt_print(20, 484, 2, 1, 1, 1, "MEM1 (FRAME HEAP BASE):");
    h0_txt_print(20, 508, 2, 0.6f, 1, 0.6f, "LIBRE ANTES DEL RT: %u B (%.2f MIB)", (unsigned)g_free_before, MIB(g_free_before));
    h0_txt_print(20, 532, 2, 0.6f, 1, 0.6f, "LIBRE DESPUES:      %u B (%.2f MIB)  CONSUMIDO %u B", (unsigned)g_free_after,
                 MIB(g_free_after), (unsigned)(g_free_before - g_free_after));
    for (int i = 0; i < 2; i++) {
        const char *state = !g_rt_used[i] ? "NO USADO EN ESTA VARIANTE" : (g_rt_ok[i] ? "OK" : "FALLO");
        h0_txt_print(20, 568.0f + 24.0f * (float)i, 2, g_rt_ok[i] ? 0.6f : (g_rt_used[i] ? 1.0f : 0.6f),
                     g_rt_ok[i] ? 1.0f : (g_rt_used[i] ? 0.3f : 0.6f), g_rt_used[i] ? 0.3f : 0.6f,
                     "RT %s: %s ADDR=%p SIZE=%u", i == 0 ? "MEM1" : "MEM2", state, g_rt_addr[i],
                     (unsigned)g_rt[i].surface.imageSize);
    }
    h0_txt_print(20, 624, 2, 0.8f, 0.8f, 0.8f, "MEM1 ES 0XF4000000..0XF5FFFFFF. SI LA ADDR DE MEM1 NO ESTA AHI, NO ES MEM1.");
    for (int i = 0; i < 7; i++) {
        h0_txt_print(10, 640.0f + 10.0f * (float)i, 1, 0.8f, 0.9f, 1.0f, "%s", g_diag[i]);
    }
    for (int i = 0; i < 2; i++) {
        if (g_rt_ok[i]) {
            h0_txt_print(20, 62.0f + 10.0f * (float)i, 1, 1, 0.8f, 0.4f, "%s", g_rb[i][0] ? g_rb[i] : "RB: (AUN SIN LEER)");
        }
    }
    if (USE_MEM1) h0_txt_print(330, 84, 2, 1, 1, 1, "MEM1");
    if (USE_MEM2) h0_txt_print(905, 84, 2, 1, 1, 1, "MEM2");
    h0_txt_upload();
}

static BOOL setup(void)
{
    if (!h0_flat_init() || !h0_txt_init()) {
        return FALSE;
    }
    if (!WHBGfxLoadGFDShaderGroup(&g_tex, 0, tex_gsh) ||
        !WHBGfxInitShaderAttribute(&g_tex, "inPos", 0, 0, GX2_ATTRIB_FORMAT_FLOAT_32_32) ||
        !WHBGfxInitShaderAttribute(&g_tex, "inUV", 0, 8, GX2_ATTRIB_FORMAT_FLOAT_32_32) ||
        !WHBGfxInitFetchShader(&g_tex) || g_tex.pixelShader->samplerVarCount < 1 ||
        g_tex.vertexShader->uniformBlockCount < 1 || g_tex.pixelShader->uniformBlockCount < 1) {
        WHBLogPrintf("fallo: shader textura");
        return FALSE;
    }
    g_tex_vs_off = g_tex.vertexShader->uniformBlocks[0].offset;
    g_tex_ps_off = g_tex.pixelShader->uniformBlocks[0].offset;
    g_sampler_loc = g_tex.pixelShader->samplerVars[0].location;
    GX2InitSampler(&g_samp, GX2_TEX_CLAMP_MODE_CLAMP, GX2_TEX_XY_FILTER_MODE_POINT);

    g_quad = h0_alloc(6 * 4 * sizeof(float), GX2_VERTEX_BUFFER_ALIGNMENT);
    const float q[6][4] = {{-.5f, .5f, 0, 0}, {.5f, .5f, 1, 0}, {.5f, -.5f, 1, 1},
                           {-.5f, .5f, 0, 0}, {.5f, -.5f, 1, 1}, {-.5f, -.5f, 0, 1}};
    memcpy(g_quad, q, sizeof(q));
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, g_quad, sizeof(q));

    /* triángulo RGB para el interior del RT */
    g_tri = h0_alloc(3 * H0_FLAT_STRIDE, GX2_VERTEX_BUFFER_ALIGNMENT);
    const float t[3][5] = {{-0.8f, -0.8f, 1, 0, 0}, {0.8f, -0.8f, 0, 1, 0}, {0.0f, 0.8f, 0, 0, 1}};
    memcpy(g_tri, t, sizeof(t));
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, g_tri, sizeof(t));

    /* tamaños (H3) */
    g_sz_color_1080 = surface_size(1920, 1080, GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8, GX2_SURFACE_USE_COLOR_BUFFER, NULL);
    g_sz_depth_1080 = surface_size(1920, 1080, GX2_SURFACE_FORMAT_FLOAT_D24_S8, GX2_SURFACE_USE_DEPTH_BUFFER, NULL);
    g_sz_color_720 = surface_size(1280, 720, GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8, GX2_SURFACE_USE_COLOR_BUFFER, NULL);
    g_sz_depth_720 = surface_size(1280, 720, GX2_SURFACE_FORMAT_FLOAT_D24_S8, GX2_SURFACE_USE_DEPTH_BUFFER, NULL);

    MEMHeapHandle mem1 = MEMGetBaseHeapHandle(MEM_BASE_HEAP_MEM1);
    g_free_before = MEMGetAllocatableSizeForFrmHeapEx(mem1, 4);
    g_rt_used[0] = USE_MEM1;
    g_rt_used[1] = USE_MEM2;
    if (USE_MEM1) {
        g_rt_ok[0] = make_rt(0, TRUE);
    }
    g_free_after = MEMGetAllocatableSizeForFrmHeapEx(mem1, 4);
    if (USE_MEM2) {
        g_rt_ok[1] = make_rt(1, FALSE);
    }

    float m[16];
    for (int i = 0; i < 2; i++) {
        g_mvp[i] = h0_alloc(256, GX2_UNIFORM_BLOCK_ALIGNMENT);
        h0_mvp(m, 0.22f, 0.22f * 16.0f / 9.0f, 0, i == 0 ? -0.45f : 0.45f, 0.3f);
        h0_put_swapped(g_mvp[i], m, 16);
        h0_invalidate_uniforms(g_mvp[i], 256);
    }

    /* diagnóstico de memoria */
    {
        uint32_t a1 = 0, s1 = 0, a2 = 0, s2 = 0;
        int r1 = OSGetMemBound(OS_MEM1, &a1, &s1);
        int r2 = OSGetMemBound(OS_MEM2, &a2, &s2);
        snprintf(g_diag[0], sizeof(g_diag[0]), "OSGETMEMBOUND MEM1 R=%d ADDR=0X%X SIZE=%u (%.2f MIB)", r1, (unsigned)a1,
                 (unsigned)s1, (double)s1 / 1048576.0);
        snprintf(g_diag[1], sizeof(g_diag[1]), "OSGETMEMBOUND MEM2 R=%d ADDR=0X%X SIZE=%u (%.2f MIB)", r2, (unsigned)a2,
                 (unsigned)s2, (double)s2 / 1048576.0);
        MEMHeapHandle hh = MEMGetBaseHeapHandle(MEM_BASE_HEAP_MEM1);
        if (hh) {
            snprintf(g_diag[2], sizeof(g_diag[2]), "HEAP MEM1 HANDLE=%p TAG=0X%X DATA=%p..%p (%.2f MIB)", (void *)hh,
                     (unsigned)hh->tag, hh->dataStart, hh->dataEnd,
                     (double)((uintptr_t)hh->dataEnd - (uintptr_t)hh->dataStart) / 1048576.0);
        } else {
            snprintf(g_diag[2], sizeof(g_diag[2]), "HEAP MEM1 HANDLE=NULL");
        }
        GX2ColorBuffer *tc = WHBGfxGetTVColourBuffer(), *dc = WHBGfxGetDRCColourBuffer();
        GX2DepthBuffer *td = WHBGfxGetTVDepthBuffer(), *dd = WHBGfxGetDRCDepthBuffer();
        snprintf(g_diag[3], sizeof(g_diag[3]), "WHB TV  COLOR %ux%u ADDR=%p SIZE=%u  DEPTH ADDR=%p SIZE=%u FMT=0X%X",
                 (unsigned)tc->surface.width, (unsigned)tc->surface.height, tc->surface.image, (unsigned)tc->surface.imageSize,
                 td->surface.image, (unsigned)td->surface.imageSize, (unsigned)td->surface.format);
        snprintf(g_diag[4], sizeof(g_diag[4]), "WHB DRC  COLOR %ux%u ADDR=%p SIZE=%u  DEPTH ADDR=%p SIZE=%u",
                 (unsigned)dc->surface.width, (unsigned)dc->surface.height, dc->surface.image, (unsigned)dc->surface.imageSize,
                 dd->surface.image, (unsigned)dd->surface.imageSize);
        snprintf(g_diag[5], sizeof(g_diag[5]), "MEM1 LIBRE: ANTES DE WHBGFXINIT=%u  TRAS WHBGFXINIT=%u  ANTES RT=%u", (unsigned)g_free_pre,
                 (unsigned)g_free_boot, (unsigned)g_free_before);
        snprintf(g_diag[6], sizeof(g_diag[6]), "BLOQUE MEM1 RESERVADO ANTES DE WHBGFXINIT: %p SIZE=%u ; ALIGN RT=%u",
                 g_mem1_block, (unsigned)g_mem1_block_size, (unsigned)g_rt_align);
        for (int i = 0; i < 7; i++) {
            WHBLogPrintf("%s", g_diag[i]);
        }
    }

    memset(&g_rt_depth, 0, sizeof(g_rt_depth));
    g_rt_depth.surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
    g_rt_depth.surface.width = RT_W;
    g_rt_depth.surface.height = RT_H;
    g_rt_depth.surface.depth = 1;
    g_rt_depth.surface.mipLevels = 1;
    g_rt_depth.surface.format = GX2_SURFACE_FORMAT_FLOAT_D24_S8;
    g_rt_depth.surface.aa = GX2_AA_MODE1X;
    g_rt_depth.surface.use = GX2_SURFACE_USE_DEPTH_BUFFER;
    g_rt_depth.surface.tileMode = GX2_TILE_MODE_DEFAULT;
    GX2CalcSurfaceSizeAndAlignment(&g_rt_depth.surface);
    g_rt_depth.viewMip = 0;
    g_rt_depth.viewFirstSlice = 0;
    g_rt_depth.viewNumSlices = 1;
    g_rt_depth.depthClear = 1.0f;
    g_rt_depth.stencilClear = 0;
    g_rt_depth.surface.image = h0_alloc(g_rt_depth.surface.imageSize, (int32_t)g_rt_depth.surface.alignment);
    if (g_rt_depth.surface.image) {
        GX2InitDepthBufferRegs(&g_rt_depth);
        g_rt_depth_ok = TRUE;
    }
    build_text();
    return TRUE;
}

static void render_rt(int i)
{
    GX2ClearColor(&g_rt[i], 0.05f, 0.05f, 0.25f, 1.0f);
    /* El clear deja el contexto sucio: se restaura y se enlaza el target con un depth de su mismo tamaño. */
    GX2SetContextState(WHBGfxGetTVContextState());
    GX2SetColorBuffer(&g_rt[i], GX2_RENDER_TARGET_0);
    if (g_rt_depth_ok) {
        GX2SetDepthBuffer(&g_rt_depth);
    }
    GX2SetTargetChannelMasks(GX2_CHANNEL_MASK_RGBA, 0, 0, 0, 0, 0, 0, 0);
    GX2SetViewport(0, 0, RT_W, RT_H, 0.0f, 1.0f);
    GX2SetScissor(0, 0, RT_W, RT_H);
    /* GX2ClearColor puede dejar estados cambiados: se fijan todos explícitamente. */
    GX2SetDepthStencilControl(FALSE, FALSE, GX2_COMPARE_FUNC_ALWAYS, FALSE, FALSE, GX2_COMPARE_FUNC_ALWAYS,
                              GX2_STENCIL_FUNCTION_KEEP, GX2_STENCIL_FUNCTION_KEEP, GX2_STENCIL_FUNCTION_KEEP,
                              GX2_COMPARE_FUNC_ALWAYS, GX2_STENCIL_FUNCTION_KEEP, GX2_STENCIL_FUNCTION_KEEP,
                              GX2_STENCIL_FUNCTION_KEEP);
    GX2SetColorControl(GX2_LOGIC_OP_COPY, 0x00, FALSE, TRUE);
    GX2SetCullOnlyControl(GX2_FRONT_FACE_CCW, FALSE, FALSE);
    h0_flat_use(g_tri, 3 * (uint32_t)H0_FLAT_STRIDE);
    h0_flat_uniforms(g_ident_mvp, g_white_tint);
    GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 3, 0, 1);
}

static void draw_scene(BOOL tv)
{
    WHBGfxClearColor(0.20f, 0.20f, 0.24f, 1.0f);
    if (!g_ok) {
        WHBGfxClearColor(0.6f, 0.0f, 0.0f, 1.0f);
        return;
    }
    GX2ColorBuffer *screen = tv ? WHBGfxGetTVColourBuffer() : WHBGfxGetDRCColourBuffer();
    float sw = (float)screen->surface.width, sh = (float)screen->surface.height;
    if (!tv) {
        return;
    }

    /* El texto se dibuja PRIMERO: si algo posterior rompe el estado, al menos se ve el diagnóstico. */
    h0_txt_draw();
    if (!g_rt_ok[0] && !g_rt_ok[1]) {
        return;
    }

    for (int i = 0; i < 2; i++) {
        if (g_rt_ok[i]) {
            render_rt(i);
        }
    }
    if (g_frame == 30) {
        for (int i = 0; i < 2; i++) {
            if (g_rt_ok[i]) readback(i);
        }
        build_text();
    }
    /* Los clears/RT dejan el contexto sucio: se restaura como en h0_state (context state + buffers + estados). */
    GX2SetContextState(WHBGfxGetTVContextState());
    GX2SetColorBuffer(screen, GX2_RENDER_TARGET_0);
    GX2SetDepthBuffer(WHBGfxGetTVDepthBuffer());
    GX2SetViewport(0, 0, sw, sh, 0.0f, 1.0f);
    GX2SetScissor(0, 0, (uint32_t)sw, (uint32_t)sh);
    GX2SetColorControl(GX2_LOGIC_OP_COPY, 0x00, FALSE, TRUE);
    GX2SetTargetChannelMasks(GX2_CHANNEL_MASK_RGBA, 0, 0, 0, 0, 0, 0, 0);
    GX2SetDepthOnlyControl(FALSE, FALSE, GX2_COMPARE_FUNC_ALWAYS);
    GX2SetCullOnlyControl(GX2_FRONT_FACE_CCW, FALSE, FALSE);

    GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
    GX2SetFetchShader(&g_tex.fetchShader);
    GX2SetVertexShader(g_tex.vertexShader);
    GX2SetPixelShader(g_tex.pixelShader);
    GX2SetAttribBuffer(0, 6 * 4 * sizeof(float), 4 * sizeof(float), g_quad);
    for (int i = 0; i < 2; i++) {
        if (!g_rt_ok[i]) {
            continue;
        }
        GX2Invalidate(GX2_INVALIDATE_MODE_TEXTURE, g_rt[i].surface.image, g_rt[i].surface.imageSize);
        GX2SetPixelTexture(&g_rt_tex[i], g_sampler_loc);
        GX2SetPixelSampler(&g_samp, g_sampler_loc);
        GX2SetVertexUniformBlock(g_tex_vs_off, 64, g_mvp[i]);
        GX2SetPixelUniformBlock(g_tex_ps_off, 16, g_white_tint);
        GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 6, 0, 1);
    }
    if (tv) {
        h0_txt_draw();
    }
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    WHBProcInit();
    WHBLogUdpInit();
#if USE_MEM1
    {
        MEMHeapHandle h1 = MEMGetBaseHeapHandle(MEM_BASE_HEAP_MEM1);
        g_free_pre = MEMGetAllocatableSizeForFrmHeapEx(h1, 4);
        g_mem1_block_size = 2u * 1024u * 1024u;
        g_mem1_block = MEMAllocFromFrmHeapEx(h1, g_mem1_block_size, 0x10000);
    }
#endif
    WHBGfxInit();
    g_free_boot = MEMGetAllocatableSizeForFrmHeapEx(MEMGetBaseHeapHandle(MEM_BASE_HEAP_MEM1), 4);
    WHBLogPrintf("MEM1 libre tras WHBGfxInit: %u", (unsigned)g_free_boot);
    g_ok = setup();

    while (WHBProcIsRunning()) {
        g_frame++;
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
