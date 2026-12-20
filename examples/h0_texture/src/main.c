/* h0_texture: prueba de texturas en GX2 (H4) + samplers en shaders de la cadena SPIR-V (H1).
 *
 * Patrón de prueba (asimétrico para detectar giros/espejos/barajado):
 *   - degradado: rojo crece hacia la derecha, verde crece hacia abajo
 *   - borde blanco de 2 px, damero oscuro de 8x8
 *   - bloque MAGENTA 12x12 en la esquina SUPERIOR IZQUIERDA y bloque CIAN 12x12 en la INFERIOR DERECHA
 *
 * Cuatro cuadros de izquierda a derecha, todos deberían verse IGUAL (el 4 es más apaisado):
 *   1) LINEAR_ALIGNED escrita directamente por la CPU (sin tiling).
 *   2) tile DEFAULT, subida con GX2CopySurface desde un staging lineal (tiling por GPU).
 *   3) TILED_1D_THIN1 con tiling hecho en CPU (fórmula propia; EXPERIMENTAL: AddrLib no está en wut).
 *   4) NPOT 100x60, tile DEFAULT, GX2CopySurface desde staging lineal.
 */
#include "h0.h"
#include "tex_gsh.h"

#define NTEX 4

static WHBGfxShaderGroup g_tex;
static uint32_t g_tex_vs_off, g_tex_ps_off, g_sampler_loc;
static GX2Texture g_t[NTEX];
static GX2Sampler g_samp;
static float *g_quad;       /* 6 vértices: x,y,u,v */
static void *g_mvp[NTEX];
static void *g_tint;
static BOOL g_ok;
static char g_info[NTEX][96];

static void pattern(int w, int h, int x, int y, uint8_t out[4])
{
    int r = (x * 255) / (w - 1), g = (y * 255) / (h - 1), b = 40;
    if (((x / 8) + (y / 8)) & 1) {
        r = r * 6 / 10; g = g * 6 / 10; b = b * 6 / 10;
    }
    if (x < 2 || y < 2 || x >= w - 2 || y >= h - 2) { r = g = b = 255; }
    if (x >= 6 && x < 18 && y >= 6 && y < 18)                 { r = 255; g = 0;   b = 255; } /* magenta, arriba-izq. */
    if (x >= w - 18 && x < w - 6 && y >= h - 18 && y < h - 6) { r = 0;   g = 255; b = 255; } /* cian, abajo-der. */
    out[0] = (uint8_t)r; out[1] = (uint8_t)g; out[2] = (uint8_t)b; out[3] = 255;
}

static BOOL make_texture(GX2Texture *t, int w, int h, GX2TileMode tile)
{
    memset(t, 0, sizeof(*t));
    t->surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
    t->surface.width = (uint32_t)w;
    t->surface.height = (uint32_t)h;
    t->surface.depth = 1;
    t->surface.mipLevels = 1;
    t->surface.format = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
    t->surface.aa = GX2_AA_MODE1X;
    t->surface.use = GX2_SURFACE_USE_TEXTURE;
    t->surface.tileMode = tile;
    t->surface.swizzle = 0;
    GX2CalcSurfaceSizeAndAlignment(&t->surface);
    t->viewFirstMip = 0;
    t->viewNumMips = 1;
    t->viewFirstSlice = 0;
    t->viewNumSlices = 1;
    t->compMap = GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_G, GX2_SQ_SEL_B, GX2_SQ_SEL_A);
    GX2InitTextureRegs(t);
    t->surface.image = h0_alloc(t->surface.imageSize, (int32_t)t->surface.alignment);
    if (!t->surface.image) {
        WHBLogPrintf("sin memoria para textura %dx%d (%u B)", w, h, (unsigned)t->surface.imageSize);
        return FALSE;
    }
    return TRUE;
}

static void fill_linear(GX2Texture *t)
{
    int w = (int)t->surface.width, h = (int)t->surface.height, pitch = (int)t->surface.pitch;
    for (int y = 0; y < h; y++) {
        uint8_t *row = (uint8_t *)t->surface.image + (size_t)y * (size_t)pitch * 4;
        for (int x = 0; x < w; x++) {
            pattern(w, h, x, y, row + x * 4);
        }
    }
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE, t->surface.image, t->surface.imageSize);
}

/* Tiling 1D THIN1, 32 bpp, no-displayable: micro-tile 8x8 de 256 B, orden de bits
 * x0 x1 y0 x2 y1 y2 (fórmula de AddrLib recordada; no verificada contra su código). */
static void fill_tiled_1d_cpu(GX2Texture *t)
{
    int w = (int)t->surface.width, h = (int)t->surface.height, pitch = (int)t->surface.pitch;
    int tiles_per_row = pitch / 8;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int x0 = x & 1, x1 = (x >> 1) & 1, x2 = (x >> 2) & 1;
            int y0 = y & 1, y1 = (y >> 1) & 1, y2 = (y >> 2) & 1;
            int pix = x0 | (x1 << 1) | (y0 << 2) | (x2 << 3) | (y1 << 4) | (y2 << 5);
            size_t tile = (size_t)(y / 8) * (size_t)tiles_per_row + (size_t)(x / 8);
            uint8_t *dst = (uint8_t *)t->surface.image + tile * 256 + (size_t)pix * 4;
            pattern(w, h, x, y, dst);
        }
    }
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE, t->surface.image, t->surface.imageSize);
}

static void describe(int i, const char *name)
{
    GX2Surface *s = &g_t[i].surface;
    snprintf(g_info[i], sizeof(g_info[i]), "%d %s: %ux%u PITCH=%u SIZE=%u ALIGN=%u TILE=%d", i + 1, name,
             (unsigned)s->width, (unsigned)s->height, (unsigned)s->pitch, (unsigned)s->imageSize,
             (unsigned)s->alignment, (int)s->tileMode);
    WHBLogPrintf("%s", g_info[i]);
}

static BOOL setup(void)
{
    if (!h0_flat_init() || !h0_txt_init()) {
        return FALSE;
    }
    if (!WHBGfxLoadGFDShaderGroup(&g_tex, 0, tex_gsh) ||
        !WHBGfxInitShaderAttribute(&g_tex, "inPos", 0, 0, GX2_ATTRIB_FORMAT_FLOAT_32_32) ||
        !WHBGfxInitShaderAttribute(&g_tex, "inUV", 0, 8, GX2_ATTRIB_FORMAT_FLOAT_32_32) ||
        !WHBGfxInitFetchShader(&g_tex)) {
        WHBLogPrintf("fallo: shader textura");
        return FALSE;
    }
    if (g_tex.vertexShader->uniformBlockCount < 1 || g_tex.pixelShader->uniformBlockCount < 1 ||
        g_tex.pixelShader->samplerVarCount < 1) {
        WHBLogPrintf("fallo: bloques/sampler (vs=%u ps=%u samp=%u)",
                     (unsigned)g_tex.vertexShader->uniformBlockCount,
                     (unsigned)g_tex.pixelShader->uniformBlockCount,
                     (unsigned)g_tex.pixelShader->samplerVarCount);
        return FALSE;
    }
    g_tex_vs_off = g_tex.vertexShader->uniformBlocks[0].offset;
    g_tex_ps_off = g_tex.pixelShader->uniformBlocks[0].offset;
    g_sampler_loc = g_tex.pixelShader->samplerVars[0].location;
    WHBLogPrintf("sampler '%s' location=%u", g_tex.pixelShader->samplerVars[0].name, (unsigned)g_sampler_loc);

    GX2InitSampler(&g_samp, GX2_TEX_CLAMP_MODE_CLAMP, GX2_TEX_XY_FILTER_MODE_POINT);

    /* quad unitario: (-0.5..0.5), v=0 arriba */
    g_quad = h0_alloc(6 * 4 * sizeof(float), GX2_VERTEX_BUFFER_ALIGNMENT);
    const float q[6][4] = {{-.5f, .5f, 0, 0}, {.5f, .5f, 1, 0}, {.5f, -.5f, 1, 1},
                           {-.5f, .5f, 0, 0}, {.5f, -.5f, 1, 1}, {-.5f, -.5f, 0, 1}};
    memcpy(g_quad, q, sizeof(q));
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, g_quad, sizeof(q));

    /* 1) lineal directa */
    if (!make_texture(&g_t[0], 64, 64, GX2_TILE_MODE_LINEAR_ALIGNED)) return FALSE;
    fill_linear(&g_t[0]);
    describe(0, "LINEAR");

    /* 2) tile DEFAULT vía GPU */
    if (!make_texture(&g_t[1], 64, 64, GX2_TILE_MODE_DEFAULT)) return FALSE;
    describe(1, "DEFAULT+GPU COPY");
    GX2Texture stg2;
    if (!make_texture(&stg2, 64, 64, GX2_TILE_MODE_LINEAR_ALIGNED)) return FALSE;
    fill_linear(&stg2);
    GX2CopySurface(&stg2.surface, 0, 0, &g_t[1].surface, 0, 0);
    GX2Invalidate(GX2_INVALIDATE_MODE_TEXTURE, g_t[1].surface.image, g_t[1].surface.imageSize);

    /* 3) 1D THIN1 con tiling de CPU */
    if (!make_texture(&g_t[2], 64, 64, GX2_TILE_MODE_TILED_1D_THIN1)) return FALSE;
    fill_tiled_1d_cpu(&g_t[2]);
    describe(2, "1D THIN1 CPU TILING");

    /* 4) NPOT 100x60 vía GPU */
    if (!make_texture(&g_t[3], 100, 60, GX2_TILE_MODE_DEFAULT)) return FALSE;
    describe(3, "NPOT+GPU COPY");
    GX2Texture stg4;
    if (!make_texture(&stg4, 100, 60, GX2_TILE_MODE_LINEAR_ALIGNED)) return FALSE;
    fill_linear(&stg4);
    GX2CopySurface(&stg4.surface, 0, 0, &g_t[3].surface, 0, 0);
    GX2Invalidate(GX2_INVALIDATE_MODE_TEXTURE, g_t[3].surface.image, g_t[3].surface.imageSize);

    /* uniforms: un mvp por cuadro + tinte blanco */
    float m[16];
    const float cx[NTEX] = {-0.75f, -0.25f, 0.25f, 0.75f};
    const float aspect = 16.0f / 9.0f;
    for (int i = 0; i < NTEX; i++) {
        g_mvp[i] = h0_alloc(256, GX2_UNIFORM_BLOCK_ALIGNMENT);
        float sx = 0.22f, sy = 0.22f * aspect;
        if (i == 3) { sy = sy * 60.0f / 100.0f; }
        h0_mvp(m, sx, sy, 0, cx[i], 0.15f);
        h0_put_swapped(g_mvp[i], m, 16);
        h0_invalidate_uniforms(g_mvp[i], 256);
    }
    g_tint = g_white_tint;

    /* texto (estático) */
    h0_txt_clear();
    h0_txt_print(20, 14, 3, 1, 1, 0, "H0 TEXTURAS: TODOS LOS CUADROS DEBEN VERSE IGUAL");
    h0_txt_print(20, 44, 2, 0.8f, 0.8f, 0.8f, "MAGENTA ARRIBA-IZQ. / CIAN ABAJO-DER. / ROJO CRECE A LA DER. / VERDE HACIA ABAJO");
    for (int i = 0; i < NTEX; i++) {
        h0_txt_print(160.0f + 320.0f * (float)i - 8, 470, 5, 1, 1, 1, "%d", i + 1);
        h0_txt_print(20, 540.0f + 24.0f * (float)i, 2, 0.6f, 1, 0.6f, "%s", g_info[i]);
    }
    h0_txt_upload();
    return TRUE;
}

static void draw_scene(BOOL with_text)
{
    WHBGfxClearColor(0.20f, 0.20f, 0.24f, 1.0f);
    if (!g_ok) {
        WHBGfxClearColor(0.6f, 0.0f, 0.0f, 1.0f);
        return;
    }
    GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
    GX2SetFetchShader(&g_tex.fetchShader);
    GX2SetVertexShader(g_tex.vertexShader);
    GX2SetPixelShader(g_tex.pixelShader);
    GX2SetAttribBuffer(0, 6 * 4 * sizeof(float), 4 * sizeof(float), g_quad);
    for (int i = 0; i < NTEX; i++) {
        GX2SetPixelTexture(&g_t[i], g_sampler_loc);
        GX2SetPixelSampler(&g_samp, g_sampler_loc);
        GX2SetVertexUniformBlock(g_tex_vs_off, 64, g_mvp[i]);
        GX2SetPixelUniformBlock(g_tex_ps_off, 16, g_tint);
        GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 6, 0, 1);
    }
    if (with_text) {
        h0_txt_draw();
    }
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
