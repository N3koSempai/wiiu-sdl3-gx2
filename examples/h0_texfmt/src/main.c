/* h0_texfmt: formatos de textura, mipmaps, filtrado y modos de wrap. Catorce cuadros (TV).
 * Cada etiqueta dice qué debe verse. Todas las subidas usan un staging LINEAR_ALIGNED y
 * GX2CopySurface (tiling por GPU, la ruta que funcionó en h0_texture).
 *   0 RGBA8 base      1 R8        2 RG8        3 RGB565      4 RGBA16F    5 sRGB8
 *   6 BC1 (damero rojo/azul)     7 mip con cuadro de 16 px (mip POINT)   8 mip con cuadro de 140 px
 *   9 filtro POINT   10 filtro LINEAR   11 WRAP   12 MIRROR   13 CLAMP   (11-13 con UV de 0 a 2)
 */
#include "h0.h"
#include "tex_gsh.h"

#define NCELL 16

enum { F_RGBA8, F_R8, F_RG8, F_565, F_RGBA16F, F_SRGB8, F_BC1, F_MIP, F_CHECK, F_565S, F_16FS };

typedef struct {
    GX2Texture tex;
    int fmt;
    BOOL ok;
} Tex;

static WHBGfxShaderGroup g_tex;
static uint32_t g_vs_off, g_ps_off, g_sloc;
static GX2Sampler g_s_lin, g_s_pt, g_s_wrap, g_s_mir, g_s_clamp, g_s_mip;
static float *g_vb[2];
static Tex g_t[11]; /* 0 rgba8,1 r8,2 rg8,3 565,4 565 swap,5 16f,6 16f swap,7 srgb,8 bc1,9 mips,10 damero */
static void *g_mvp[NCELL];
static BOOL g_ok;
static char g_info[3][120];

typedef struct { int tex; GX2Sampler *samp; int vb; float cx, cy, size; } Cell;
static Cell g_cell[NCELL];

static uint16_t f2h(float f)
{
    uint32_t x;
    memcpy(&x, &f, 4);
    uint32_t sign = (x >> 16) & 0x8000;
    int32_t e = (int32_t)((x >> 23) & 0xff) - 127 + 15;
    uint32_t m = x & 0x7fffff;
    if (e <= 0) return (uint16_t)sign;
    if (e >= 31) return (uint16_t)(sign | 0x7c00);
    return (uint16_t)(sign | ((uint32_t)e << 10) | (m >> 13));
}

static BOOL make_tex(GX2Texture *t, int w, int h, GX2SurfaceFormat fmt, GX2TileMode tile, int mips)
{
    memset(t, 0, sizeof(*t));
    t->surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
    t->surface.width = (uint32_t)w;
    t->surface.height = (uint32_t)h;
    t->surface.depth = 1;
    t->surface.mipLevels = (uint32_t)mips;
    t->surface.format = fmt;
    t->surface.aa = GX2_AA_MODE1X;
    t->surface.use = GX2_SURFACE_USE_TEXTURE;
    t->surface.tileMode = tile;
    GX2CalcSurfaceSizeAndAlignment(&t->surface);
    if (t->surface.imageSize == 0) {
        WHBLogPrintf("formato 0x%x: imageSize=0", (unsigned)fmt);
        return FALSE;
    }
    t->viewFirstMip = 0;
    t->viewNumMips = (uint32_t)mips;
    t->viewFirstSlice = 0;
    t->viewNumSlices = 1;
    t->compMap = GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_G, GX2_SQ_SEL_B, GX2_SQ_SEL_A);
    GX2InitTextureRegs(t);
    t->surface.image = h0_alloc(t->surface.imageSize, (int32_t)t->surface.alignment);
    if (mips > 1 && t->surface.mipmapSize) {
        t->surface.mipmaps = h0_alloc(t->surface.mipmapSize, (int32_t)t->surface.alignment);
        if (!t->surface.mipmaps) return FALSE;
    }
    return t->surface.image != NULL;
}

/* valor base del degradado en (x,y) */
static void grad(int w, int h, int x, int y, float c[4])
{
    c[0] = (float)x / (float)(w - 1);
    c[1] = (float)y / (float)(h - 1);
    c[2] = 0.25f;
    c[3] = 1.0f;
}

static void put_texel(int fmt, uint8_t *p, const float c[4])
{
    switch (fmt) {
    case F_RGBA8:
    case F_SRGB8:
        for (int i = 0; i < 4; i++) p[i] = (uint8_t)(c[i] * 255.0f + 0.5f);
        break;
    case F_R8:
        p[0] = (uint8_t)(c[0] * 255.0f + 0.5f);
        break;
    case F_RG8:
        p[0] = (uint8_t)(c[0] * 255.0f + 0.5f);
        p[1] = (uint8_t)(c[1] * 255.0f + 0.5f);
        break;
    case F_565:
    case F_565S: {
        /* UNORM_R5_G6_B5 de GX2: R en los bits bajos (0..4), G 5..10, B 11..15 del valor little-endian */
        uint16_t v = (uint16_t)(((int)(c[2] * 31.0f + 0.5f) << 11) | ((int)(c[1] * 63.0f + 0.5f) << 5) |
                                (int)(c[0] * 31.0f + 0.5f));
        if (fmt == F_565S) v = (uint16_t)__builtin_bswap16(v);
        memcpy(p, &v, 2); /* big-endian de la CPU (o invertido en F_565S) */
        break;
    }
    case F_RGBA16F:
    case F_16FS:
        for (int i = 0; i < 4; i++) {
            uint16_t v = f2h(c[i]);
            if (fmt == F_16FS) v = (uint16_t)__builtin_bswap16(v);
            memcpy(p + i * 2, &v, 2);
        }
        break;
    }
}

static int bpt(int fmt)
{
    switch (fmt) {
    case F_R8: return 1;
    case F_RG8: case F_565: case F_565S: return 2;
    case F_RGBA16F: case F_16FS: return 8;
    default: return 4;
    }
}

static GX2SurfaceFormat gx_fmt(int fmt)
{
    switch (fmt) {
    case F_R8: return GX2_SURFACE_FORMAT_UNORM_R8;
    case F_RG8: return GX2_SURFACE_FORMAT_UNORM_R8_G8;
    case F_565: case F_565S: return GX2_SURFACE_FORMAT_UNORM_R5_G6_B5;
    case F_RGBA16F: case F_16FS: return GX2_SURFACE_FORMAT_FLOAT_R16_G16_B16_A16;
    case F_SRGB8: return GX2_SURFACE_FORMAT_SRGB_R8_G8_B8_A8;
    case F_BC1: return GX2_SURFACE_FORMAT_UNORM_BC1;
    default: return GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
    }
}

/* Staging lineal -> destino (nivel `level`), rellenando con `fill`. */
typedef void (*FillFn)(GX2Texture *stg, int fmt, int level);

static void fill_grad(GX2Texture *stg, int fmt, int level)
{
    (void)level;
    int w = (int)stg->surface.width, h = (int)stg->surface.height, pitch = (int)stg->surface.pitch;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            float c[4];
            grad(w, h, x, y, c);
            put_texel(fmt, (uint8_t *)stg->surface.image + ((size_t)y * (size_t)pitch + (size_t)x) * (size_t)bpt(fmt), c);
        }
    }
}

static void fill_bc1(GX2Texture *stg, int fmt, int level)
{
    (void)fmt; (void)level;
    int bw = (int)stg->surface.width / 4, bh = (int)stg->surface.height / 4;
    int blocks_per_row = (int)stg->surface.pitch; /* para BC1 el pitch de GX2 cuenta BLOQUES */
    for (int by = 0; by < bh; by++) {
        for (int bx = 0; bx < bw; bx++) {
            uint8_t *b = (uint8_t *)stg->surface.image + ((size_t)by * (size_t)blocks_per_row + (size_t)bx) * 8;
            const uint8_t c0c1[4] = {0x00, 0xF8, 0x1F, 0x00}; /* c0 = rojo 565 LE, c1 = azul 565 LE */
            memcpy(b, c0c1, 4);
            memset(b + 4, ((bx + by) & 1) ? 0x55 : 0x00, 4);   /* índices: todos c1 o todos c0 */
        }
    }
}

static const float kMipCol[7][3] = {{1, 0, 0}, {1, 0.5f, 0}, {1, 1, 0}, {0, 1, 0}, {0, 1, 1}, {0, 0.3f, 1}, {1, 0, 1}};

static void fill_mip(GX2Texture *stg, int fmt, int level)
{
    (void)fmt;
    int w = (int)stg->surface.width, h = (int)stg->surface.height, pitch = (int)stg->surface.pitch;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            uint8_t *p = (uint8_t *)stg->surface.image + ((size_t)y * (size_t)pitch + (size_t)x) * 4;
            p[0] = (uint8_t)(kMipCol[level][0] * 255); p[1] = (uint8_t)(kMipCol[level][1] * 255);
            p[2] = (uint8_t)(kMipCol[level][2] * 255); p[3] = 255;
        }
    }
}

static void fill_check(GX2Texture *stg, int fmt, int level)
{
    (void)fmt; (void)level;
    int w = (int)stg->surface.width, h = (int)stg->surface.height, pitch = (int)stg->surface.pitch;
    static const uint8_t col[4][3] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 0}};
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            uint8_t *p = (uint8_t *)stg->surface.image + ((size_t)y * (size_t)pitch + (size_t)x) * 4;
            const uint8_t *c = col[((x / 2) & 1) | (((y / 2) & 1) << 1)];
            p[0] = c[0]; p[1] = c[1]; p[2] = c[2]; p[3] = 255;
        }
    }
}

static BOOL upload(Tex *t, int w, int h, int fmt, int mips, FillFn fill)
{
    t->fmt = fmt;
    t->ok = FALSE;
    GX2SurfaceFormat gf = gx_fmt(fmt);
    if (!make_tex(&t->tex, w, h, gf, GX2_TILE_MODE_DEFAULT, mips)) {
        return FALSE;
    }
    if (fmt == F_R8) {
        t->tex.compMap = GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_R, GX2_SQ_SEL_R, GX2_SQ_SEL_1);
        GX2InitTextureRegs(&t->tex);
    } else if (fmt == F_RG8) {
        t->tex.compMap = GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_G, GX2_SQ_SEL_0, GX2_SQ_SEL_1);
        GX2InitTextureRegs(&t->tex);
    }
    for (int l = 0; l < mips; l++) {
        GX2Texture stg;
        if (!make_tex(&stg, w >> l, h >> l, gf, GX2_TILE_MODE_LINEAR_ALIGNED, 1)) {
            return FALSE;
        }
        fill(&stg, fmt, l);
        GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE, stg.surface.image, stg.surface.imageSize);
        GX2CopySurface(&stg.surface, 0, 0, &t->tex.surface, (uint32_t)l, 0);
    }
    GX2Invalidate(GX2_INVALIDATE_MODE_TEXTURE, t->tex.surface.image, t->tex.surface.imageSize);
    if (t->tex.surface.mipmaps) {
        GX2Invalidate(GX2_INVALIDATE_MODE_TEXTURE, t->tex.surface.mipmaps, t->tex.surface.mipmapSize);
    }
    t->ok = TRUE;
    return TRUE;
}

static void init_vb(int i, float uvmax)
{
    g_vb[i] = h0_alloc(6 * 4 * sizeof(float), GX2_VERTEX_BUFFER_ALIGNMENT);
    const float u = uvmax;
    const float q[6][4] = {{-.5f, .5f, 0, 0}, {.5f, .5f, u, 0}, {.5f, -.5f, u, u},
                           {-.5f, .5f, 0, 0}, {.5f, -.5f, u, u}, {-.5f, -.5f, 0, u}};
    memcpy(g_vb[i], q, sizeof(q));
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, g_vb[i], sizeof(q));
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
    g_vs_off = g_tex.vertexShader->uniformBlocks[0].offset;
    g_ps_off = g_tex.pixelShader->uniformBlocks[0].offset;
    g_sloc = g_tex.pixelShader->samplerVars[0].location;

    GX2InitSampler(&g_s_lin, GX2_TEX_CLAMP_MODE_CLAMP, GX2_TEX_XY_FILTER_MODE_LINEAR);
    GX2InitSampler(&g_s_pt, GX2_TEX_CLAMP_MODE_CLAMP, GX2_TEX_XY_FILTER_MODE_POINT);
    GX2InitSampler(&g_s_wrap, GX2_TEX_CLAMP_MODE_WRAP, GX2_TEX_XY_FILTER_MODE_POINT);
    GX2InitSampler(&g_s_mir, GX2_TEX_CLAMP_MODE_MIRROR, GX2_TEX_XY_FILTER_MODE_POINT);
    GX2InitSampler(&g_s_clamp, GX2_TEX_CLAMP_MODE_CLAMP, GX2_TEX_XY_FILTER_MODE_POINT);
    GX2InitSampler(&g_s_mip, GX2_TEX_CLAMP_MODE_CLAMP, GX2_TEX_XY_FILTER_MODE_POINT);
    GX2InitSamplerZMFilter(&g_s_mip, GX2_TEX_Z_FILTER_MODE_NONE, GX2_TEX_MIP_FILTER_MODE_POINT);
    GX2InitSamplerLOD(&g_s_mip, 0.0f, 13.0f, 0.0f);

    init_vb(0, 1.0f);
    init_vb(1, 2.0f);

    upload(&g_t[0], 64, 64, F_RGBA8, 1, fill_grad);
    upload(&g_t[1], 64, 64, F_R8, 1, fill_grad);
    upload(&g_t[2], 64, 64, F_RG8, 1, fill_grad);
    upload(&g_t[3], 64, 64, F_565, 1, fill_grad);
    upload(&g_t[4], 64, 64, F_565S, 1, fill_grad);
    upload(&g_t[5], 64, 64, F_RGBA16F, 1, fill_grad);
    upload(&g_t[6], 64, 64, F_16FS, 1, fill_grad);
    upload(&g_t[7], 64, 64, F_SRGB8, 1, fill_grad);
    upload(&g_t[8], 64, 64, F_BC1, 1, fill_bc1);
    upload(&g_t[9], 64, 64, F_MIP, 7, fill_mip);
    upload(&g_t[10], 8, 8, F_CHECK, 1, fill_check);

    snprintf(g_info[0], sizeof(g_info[0]), "BC1: OK=%d PITCH=%u SIZE=%u TILE=%d", g_t[8].ok,
             (unsigned)g_t[8].tex.surface.pitch, (unsigned)g_t[8].tex.surface.imageSize, (int)g_t[8].tex.surface.tileMode);
    snprintf(g_info[1], sizeof(g_info[1]), "MIPS: OK=%d LEVELS=%u IMG=%u MIPSIZE=%u", g_t[9].ok,
             (unsigned)g_t[9].tex.surface.mipLevels, (unsigned)g_t[9].tex.surface.imageSize,
             (unsigned)g_t[9].tex.surface.mipmapSize);
    snprintf(g_info[2], sizeof(g_info[2]), "OK: RGBA8=%d R8=%d RG8=%d 565=%d/%d 16F=%d/%d SRGB=%d", g_t[0].ok, g_t[1].ok,
             g_t[2].ok, g_t[3].ok, g_t[4].ok, g_t[5].ok, g_t[6].ok, g_t[7].ok);
    for (int i = 0; i < 3; i++) WHBLogPrintf("%s", g_info[i]);

    /* celdas: tex, sampler, vb, tamaño (px de diseño 1280x720) */
    const Cell c[NCELL] = {
        {0, &g_s_lin, 0, 0, 0, 120}, {1, &g_s_lin, 0, 0, 0, 120}, {2, &g_s_lin, 0, 0, 0, 120},
        {3, &g_s_lin, 0, 0, 0, 120}, {4, &g_s_lin, 0, 0, 0, 120}, {5, &g_s_lin, 0, 0, 0, 120},
        {6, &g_s_lin, 0, 0, 0, 120}, {7, &g_s_lin, 0, 0, 0, 120}, {8, &g_s_pt, 0, 0, 0, 120},
        {9, &g_s_mip, 0, 0, 0, 16},  {9, &g_s_mip, 0, 0, 0, 120}, {10, &g_s_pt, 0, 0, 0, 120},
        {10, &g_s_lin, 0, 0, 0, 120}, {0, &g_s_wrap, 1, 0, 0, 120}, {0, &g_s_mir, 1, 0, 0, 120},
        {0, &g_s_clamp, 1, 0, 0, 120},
    };
    for (int i = 0; i < NCELL; i++) {
        g_cell[i] = c[i];
        g_cell[i].cx = 10.0f + 210.0f * (float)(i % 6) + 60.0f;
        g_cell[i].cy = 70.0f + 200.0f * (float)(i / 6) + 60.0f;
        float m[16];
        h0_mvp(m, g_cell[i].size / H0_DW * 2.0f, g_cell[i].size / H0_DH * 2.0f, 0, g_cell[i].cx / H0_DW * 2.0f - 1.0f,
               1.0f - g_cell[i].cy / H0_DH * 2.0f);
        g_mvp[i] = h0_alloc(256, GX2_UNIFORM_BLOCK_ALIGNMENT);
        h0_put_swapped(g_mvp[i], m, 16);
        h0_invalidate_uniforms(g_mvp[i], 256);
    }

    const char *lab[NCELL][2] = {
        {"0 RGBA8 BASE", "R->DER G->ABAJO"}, {"1 R8", "GRIS A LA DER"},
        {"2 RG8", "R->DER G->ABAJO"},        {"3 RGB565", "COMO 0 BANDAS"},
        {"4 565 BYTESWAP", "COMO 0 BANDAS"}, {"5 RGBA16F", "COMO 0"},
        {"6 16F BYTESWAP", "COMO 0"},        {"7 SRGB RGBA8", "COMO 0 OSCURO"},
        {"8 BC1", "ROJO/AZUL 4PX"},          {"9 MIP 16PX", "AMARILLO (+-1)"},
        {"10 MIP 120PX", "ROJO"},            {"11 POINT", "PIXELES DUROS"},
        {"12 LINEAR", "SUAVE"},              {"13 WRAP 0..2", "2X2 IGUALES"},
        {"14 MIRROR 0..2", "2X2 ESPEJADAS"}, {"15 CLAMP 0..2", "1 COPIA+BORDES"},
    };
    h0_txt_clear();
    h0_txt_print(20, 8, 3, 1, 1, 0, "H0 FORMATOS DE TEXTURA (TV)");
    h0_txt_print(20, 40, 2, 0.7f, 0.7f, 0.7f, "COMPARA CADA CUADRO CON SU ETIQUETA");
    for (int i = 0; i < NCELL; i++) {
        float x = 10.0f + 210.0f * (float)(i % 6), y = 70.0f + 200.0f * (float)(i / 6) + 128.0f;
        h0_txt_print(x, y, 2, 0.6f, 1, 0.6f, "%s", lab[i][0]);
        h0_txt_print(x, y + 18, 2, 0.6f, 1, 0.6f, "%s", lab[i][1]);
    }
    for (int i = 0; i < 3; i++) {
        h0_txt_print(20, 672.0f + 14.0f * (float)i, 1, 0.8f, 0.8f, 0.8f, "%s", g_info[i]);
    }
    h0_txt_upload();
    return TRUE;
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
    GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
    GX2SetFetchShader(&g_tex.fetchShader);
    GX2SetVertexShader(g_tex.vertexShader);
    GX2SetPixelShader(g_tex.pixelShader);
    for (int i = 0; i < NCELL; i++) {
        const Cell *c = &g_cell[i];
        if (!g_t[c->tex].ok) {
            continue;
        }
        GX2SetAttribBuffer(0, 6 * 4 * sizeof(float), 4 * sizeof(float), g_vb[c->vb]);
        GX2SetPixelTexture(&g_t[c->tex].tex, g_sloc);
        GX2SetPixelSampler(c->samp, g_sloc);
        GX2SetVertexUniformBlock(g_vs_off, 64, g_mvp[i]);
        GX2SetPixelUniformBlock(g_ps_off, 16, g_white_tint);
        GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 6, 0, 1);
    }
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
