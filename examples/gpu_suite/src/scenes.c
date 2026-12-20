/* gpu_suite: escenas con autoverificación. Cada una renderiza a un RT de 128x128, lo descarga y comprueba píxeles. */
#include "suite.h"
#include "col_gsh.h"
#include "inst_gsh.h"
#include "locs_gsh.h"
#include "tex_gsh.h"
#include "tex2_gsh.h"
#include "multi_gsh.h"
#include "mrt_gsh.h"

/* En emuladores sin lectura de RT (Cemu) la caché de texturas confunde direcciones reutilizadas: ahí no se liberan texturas. */
static void rel_tex(SDL_GPUDevice *d, SDL_GPUTexture *t)
{
    if (!g_no_readback) {
        (SDL_ReleaseGPUTexture)(d, t);
    }
}
#define SDL_ReleaseGPUTexture(d, t) rel_tex(d, t)
static SDL_GPUShader *g_col_vs, *g_col_fs, *g_inst_vs, *g_locs_vs, *g_tex_vs, *g_tex_fs, *g_tex2_fs;
static SDL_GPUShader *g_multi_vs, *g_multi_fs, *g_mrt_fs;
static SDL_GPUSampler *g_samp_nearest, *g_samp_linear;

#define CLEAR_R 0.1f
#define CLEAR_G 0.1f
#define CLEAR_B 0.1f
#define BG 26   /* 0.1 * 255 */

static const Vtx kTri[3] = {
    {0.0f, -0.7f, 0.5f, 1, 0, 0, 1},
    {-0.7f, 0.7f, 0.5f, 0, 1, 0, 1},
    {0.7f, 0.7f, 0.5f, 0, 0, 1, 1},
};

static SDL_GPUSampler *mk_sampler(SDL_GPUFilter f, SDL_GPUSamplerMipmapMode mm, SDL_GPUSamplerAddressMode a)
{
    SDL_GPUSamplerCreateInfo si;
    SDL_zero(si);
    si.min_filter = f;
    si.mag_filter = f;
    si.mipmap_mode = mm;
    si.address_mode_u = a;
    si.address_mode_v = a;
    si.address_mode_w = a;
    si.max_lod = 13.0f;
    SDL_GPUSampler *s = SDL_CreateGPUSampler(S.dev, &si);
    if (!s) {
        fail("CreateSampler: %s", SDL_GetError());
    }
    return s;
}

static SDL_GPURenderPass *begin_pass(SDL_GPUCommandBuffer *cb, SDL_GPUTexture *rt, float r, float g, float b, float a)
{
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = rt;
    ct.clear_color = (SDL_FColor){r, g, b, a};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    return SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
}

static void push_mvp(SDL_GPUCommandBuffer *cb, float tx, float ty, float sx, float sy)
{
    float m[16];
    mat_trs(m, tx, ty, sx, sy);
    SDL_PushGPUVertexUniformData(cb, 0, m, sizeof(m));
}

static void push_tint(SDL_GPUCommandBuffer *cb, float r, float g, float b, float a)
{
    float t[4] = {r, g, b, a};
    SDL_PushGPUFragmentUniformData(cb, 0, t, sizeof(t));
}

static void submit_wait(SDL_GPUCommandBuffer *cb)
{
    SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
    if (f) {
        SDL_WaitForGPUFences(S.dev, true, &f, 1);
        SDL_ReleaseGPUFence(S.dev, f);
    }
}

static SDL_GPUGraphicsPipeline *col_pipe(void)
{
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    return mk_pipe(&c);
}

/* Dibuja `n` vértices Vtx con el pipeline dado, mvp identidad y tinte blanco; devuelve el RT descargado. */
static Uint8 *draw_basic(SDL_GPUGraphicsPipeline *pipe, SDL_GPUBuffer *vb, Uint32 nverts, SDL_GPUTexture **out_rt)
{
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!rt || !pipe || !vb) {
        return NULL;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, CLEAR_R, CLEAR_G, CLEAR_B, 1);
    SDL_BindGPUGraphicsPipeline(rp, pipe);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    push_mvp(cb, 0, 0, 1, 1);
    push_tint(cb, 1, 1, 1, 1);
    SDL_DrawGPUPrimitives(rp, nverts, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    if (out_rt) {
        *out_rt = rt;
    }
    return download_rt(rt, RT_W, RT_H);
}

static bool dom(const Uint8 *img, int x, int y, char ch)
{
    int r, g, b, a;
    px_get(img, RT_W, x, y, &r, &g, &b, &a);
    switch (ch) {
    case 'r': return r > 150 && g < 100 && b < 100;
    case 'g': return g > 150 && r < 100 && b < 100;
    case 'b': return b > 150 && r < 100 && g < 100;
    case 'y': return r > 150 && g > 150 && b < 100;
    case 'k': return r < 40 && g < 40 && b < 40;   /* fondo */
    default: return false;
    }
}

static void getrgb(const Uint8 *img, int x, int y, char *out)
{
    int r, g, b, a;
    px_get(img, RT_W, x, y, &r, &g, &b, &a);
    snprintf(out, 24, "(%d,%d,%d,%d)", r, g, b, a);
}

#define CKDOM(img, x, y, ch, what)                                                        \
    do {                                                                                  \
        if (!dom(img, x, y, ch)) {                                                        \
            char _s[24];                                                                  \
            getrgb(img, x, y, _s);                                                        \
            fail("%s en (%d,%d): esperado '%c', hay %s", what, x, y, ch, _s);             \
        }                                                                                 \
    } while (0)

/* ---------- escenas ---------- */

static void sc_clear(void)
{
    begin_test("S01 CLEAR");
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, 0.2f, 0.4f, 0.8f, 1.0f);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    CK(img != NULL, "sin descarga");
    if (img) {
        int r, g, b, a;
        px_get(img, RT_W, 64, 64, &r, &g, &b, &a);
        if (r == 0 && g == 0 && b == 0 && a == 0) {
            /* calibración: lo renderizado por la GPU no llega a la CPU (Cemu). Las demás escenas se validan por miniatura. */
            g_no_readback = true;
            skip("este entorno no devuelve a la CPU el contenido de un RT: lectura desactivada (miniaturas)");
        } else {
            CK(near_px(img, RT_W, 64, 64, 51, 102, 204, 3), "color de clear incorrecto");
        }
        SDL_free(img);
    }
    S.cur->thumb = rt;
}

static void sc_triangle(void)
{
    begin_test("S02 TRIANGULO (VK)");
    SDL_GPUGraphicsPipeline *p = col_pipe();
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, kTri, sizeof(kTri));
    SDL_GPUTexture *rt = NULL;
    Uint8 *img = draw_basic(p, vb, 3, &rt);
    if (img) {
        CKDOM(img, 64, 36, 'r', "vertice superior (rojo)");
        CKDOM(img, 24, 100, 'g', "vertice inf-izq (verde)");
        CKDOM(img, 104, 100, 'b', "vertice inf-der (azul)");
        CKDOM(img, 4, 4, 'k', "fondo");
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void quad_verts(Vtx *v, int base)
{
    /* TL rojo, TR verde, BR azul, BL amarillo (convención Vulkan: y=-1 arriba) */
    v[base + 0] = (Vtx){-0.8f, -0.8f, 0.5f, 1, 0, 0, 1};
    v[base + 1] = (Vtx){0.8f, -0.8f, 0.5f, 0, 1, 0, 1};
    v[base + 2] = (Vtx){0.8f, 0.8f, 0.5f, 0, 0, 1, 1};
    v[base + 3] = (Vtx){-0.8f, 0.8f, 0.5f, 1, 1, 0, 1};
}

static void check_quad(const Uint8 *img)
{
    CKDOM(img, 22, 22, 'r', "esquina sup-izq");
    CKDOM(img, 106, 22, 'g', "esquina sup-der");
    CKDOM(img, 106, 106, 'b', "esquina inf-der");
    CKDOM(img, 22, 106, 'y', "esquina inf-izq");
    CKDOM(img, 4, 4, 'k', "fondo");
}

static void indexed(bool u32, bool base_and_first)
{
    SDL_GPUGraphicsPipeline *p = col_pipe();
    Vtx v[8];
    SDL_zero(v);
    for (int i = 0; i < 4; i++) {
        v[i] = (Vtx){0, 0, 0.5f, 0, 0, 0, 1};   /* vértices "basura" (negros): solo se usan con vertex_offset */
    }
    quad_verts(v, base_and_first ? 4 : 0);
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    Uint16 i16[9] = {9, 9, 9, 0, 1, 2, 0, 2, 3};
    Uint32 i32[9] = {9, 9, 9, 0, 1, 2, 0, 2, 3};
    SDL_GPUBuffer *ib = u32 ? mk_buffer(SDL_GPU_BUFFERUSAGE_INDEX, i32, sizeof(i32)) : mk_buffer(SDL_GPU_BUFFERUSAGE_INDEX, i16, sizeof(i16));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!p || !vb || !ib || !rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, CLEAR_R, CLEAR_G, CLEAR_B, 1);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0}, bi = {ib, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    SDL_BindGPUIndexBuffer(rp, &bi, u32 ? SDL_GPU_INDEXELEMENTSIZE_32BIT : SDL_GPU_INDEXELEMENTSIZE_16BIT);
    push_mvp(cb, 0, 0, 1, 1);
    push_tint(cb, 1, 1, 1, 1);
    SDL_DrawGPUIndexedPrimitives(rp, 6, 1, base_and_first ? 3 : 3, base_and_first ? 4 : 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        check_quad(img);
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUBuffer(S.dev, ib);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_indexed(void)
{
    begin_test("S03 INDEXADO U16");
    indexed(false, false);
    begin_test("S04 INDEXADO U32+BASE");
    indexed(true, true);
}

static void instances(Uint32 first_instance, const char *name)
{
    begin_test("%s", name);
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_inst_vs;
    c.fs = g_col_fs;
    c.layout = 1;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    Vtx v[3] = {
        {0.0f, -0.15f, 0.5f, 1, 0, 0, 1},
        {-0.15f, 0.15f, 0.5f, 1, 0, 0, 1},
        {0.15f, 0.15f, 0.5f, 1, 0, 0, 1},
    };
    float off[8] = {-0.6f, 0, -0.2f, 0, 0.2f, 0, 0.6f, 0};
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUBuffer *ib = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, off, sizeof(off));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!p || !vb || !ib || !rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, CLEAR_R, CLEAR_G, CLEAR_B, 1);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b[2] = {{vb, 0}, {ib, 0}};
    SDL_BindGPUVertexBuffers(rp, 0, b, 2);
    push_mvp(cb, 0, 0, 1, 1);
    push_tint(cb, 1, 1, 1, 1);
    SDL_DrawGPUPrimitives(rp, 3, first_instance ? 2 : 4, 0, first_instance);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        const int cx[4] = {26, 51, 77, 102};
        for (int i = 0; i < 4; i++) {
            bool expect = first_instance ? i >= 2 : true;
            if (dom(img, cx[i], 66, 'r') != expect) {
                char s[24];
                getrgb(img, cx[i], 66, s);
                fail("instancia %d: %s (esperado %s)", i, s, expect ? "triangulo" : "fondo");
            }
        }
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUBuffer(S.dev, ib);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_instances(void)
{
    instances(0, "S05 INSTANCIAS ATRIBUTO");
    instances(2, "S06 PRIMERA INSTANCIA=2");
}

static void sc_uniforms(void)
{
    begin_test("S07 UNIFORMS POR DRAW");
    SDL_GPUGraphicsPipeline *p = col_pipe();
    Vtx v[3] = {
        {0.0f, -0.5f, 0.5f, 1, 1, 1, 1},
        {-0.5f, 0.5f, 0.5f, 1, 1, 1, 1},
        {0.5f, 0.5f, 0.5f, 1, 1, 1, 1},
    };
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!p || !vb || !rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, CLEAR_R, CLEAR_G, CLEAR_B, 1);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    const float tx[3] = {-0.6f, 0.0f, 0.6f};
    const float col[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int i = 0; i < 3; i++) {
        push_mvp(cb, tx[i], 0, 0.4f, 0.4f);
        push_tint(cb, col[i][0], col[i][1], col[i][2], 1);
        SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0);
    }
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        CKDOM(img, 26, 70, 'r', "draw 0 (rojo)");
        CKDOM(img, 64, 70, 'g', "draw 1 (verde)");
        CKDOM(img, 102, 70, 'b', "draw 2 (azul)");
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_multi_ubo(void)
{
    begin_test("S08 VARIOS UBO (SLOTS 0/1)");
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_multi_vs;
    c.fs = g_multi_fs;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    Vtx v[6];
    quad_verts(v, 0);
    v[4] = v[0];
    v[5] = v[2];
    v[0] = (Vtx){-1, -1, 0.5f, 0.5f, 0.5f, 0.5f, 1};
    v[1] = (Vtx){1, -1, 0.5f, 0.5f, 0.5f, 0.5f, 1};
    v[2] = (Vtx){1, 1, 0.5f, 0.5f, 0.5f, 0.5f, 1};
    v[3] = (Vtx){-1, -1, 0.5f, 0.5f, 0.5f, 0.5f, 1};
    v[4] = (Vtx){1, 1, 0.5f, 0.5f, 0.5f, 0.5f, 1};
    v[5] = (Vtx){-1, 1, 0.5f, 0.5f, 0.5f, 0.5f, 1};
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!p || !vb || !rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    float m[16];
    mat_trs(m, 0, 0, 1, 1);
    float add[4] = {0.2f, 0, 0, 0}, tint[4] = {1, 1, 0, 1}, off[4] = {0, 0, 0.3f, 0};
    SDL_PushGPUVertexUniformData(cb, 0, m, sizeof(m));
    SDL_PushGPUVertexUniformData(cb, 1, add, sizeof(add));
    SDL_PushGPUFragmentUniformData(cb, 0, tint, sizeof(tint));
    SDL_PushGPUFragmentUniformData(cb, 1, off, sizeof(off));
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        /* (0.5+0.2, 0.5, 0.5) * (1,1,0,1) + (0,0,0.3) = (0.7, 0.5, 0.3) -> (179,128,77) */
        if (!near_px(img, RT_W, 64, 64, 179, 128, 77, 6)) {
            char s[24];
            getrgb(img, 64, 64, s);
            fail("combinacion de slots: %s, esperado (179,128,77)", s);
        }
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_locs(void)
{
    begin_test("S09 UBICACIONES 0 Y 2");
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_locs_vs;
    c.fs = g_col_fs;
    c.layout = 2;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, kTri, sizeof(kTri));
    SDL_GPUTexture *rt = NULL;
    Uint8 *img = draw_basic(p, vb, 3, &rt);
    if (img) {
        CKDOM(img, 64, 36, 'r', "vertice superior (rojo)");
        CKDOM(img, 24, 100, 'g', "vertice inf-izq (verde)");
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_unorm8(void)
{
    begin_test("S10 ATRIBUTO UBYTE4_NORM");
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    c.layout = 4;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    VtxU8 v[3] = {
        {0.0f, -0.7f, 0.5f, 255, 0, 0, 255},
        {-0.7f, 0.7f, 0.5f, 0, 255, 0, 255},
        {0.7f, 0.7f, 0.5f, 0, 0, 255, 255},
    };
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = NULL;
    Uint8 *img = draw_basic(p, vb, 3, &rt);
    if (img) {
        CKDOM(img, 64, 36, 'r', "vertice superior (rojo)");
        CKDOM(img, 24, 100, 'g', "vertice inf-izq (verde)");
        CKDOM(img, 104, 100, 'b', "vertice inf-der (azul)");
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_many_draws(void)
{
    begin_test("S11 4096 DRAWS (ANILLO)");
    SDL_GPUGraphicsPipeline *p = col_pipe();
    Vtx v[6] = {
        {-1, -1, 0.5f, 1, 1, 1, 1}, {1, -1, 0.5f, 1, 1, 1, 1}, {1, 1, 0.5f, 1, 1, 1, 1},
        {-1, -1, 0.5f, 1, 1, 1, 1}, {1, 1, 0.5f, 1, 1, 1, 1},  {-1, 1, 0.5f, 1, 1, 1, 1},
    };
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!p || !vb || !rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    for (int cy = 0; cy < 64; cy++) {
        for (int cx = 0; cx < 64; cx++) {
            push_mvp(cb, -1.0f + (cx + 0.5f) * (2.0f / 64.0f), -1.0f + (cy + 0.5f) * (2.0f / 64.0f), 1.0f / 64.0f, 1.0f / 64.0f);
            push_tint(cb, (float)(cx * 4) / 255.0f, (float)(cy * 4) / 255.0f, 0.5f, 1);
            SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
        }
    }
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        const int cells[4][2] = {{3, 5}, {30, 40}, {63, 63}, {50, 2}};
        for (int i = 0; i < 4; i++) {
            int cx = cells[i][0], cy = cells[i][1];
            if (!near_px(img, RT_W, cx * 2, cy * 2, cx * 4, cy * 4, 128, 4)) {
                char s[24];
                getrgb(img, cx * 2, cy * 2, s);
                fail("celda (%d,%d): %s, esperado (%d,%d,128)", cx, cy, s, cx * 4, cy * 4);
            }
        }
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

/* ---------- texturas ---------- */

static SDL_GPUGraphicsPipeline *tex_pipe(SDL_GPUShader *fs, bool blend)
{
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_tex_vs;
    c.fs = fs;
    c.layout = 3;
    c.blend = blend;
    return mk_pipe(&c);
}

static void tex_quad_verts(VtxTex *v, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1)
{
    /* x/y en NDC Vulkan (y=-1 arriba); u,v con origen arriba-izquierda */
    v[0] = (VtxTex){x0, y0, 0.5f, u0, v0};
    v[1] = (VtxTex){x1, y0, 0.5f, u1, v0};
    v[2] = (VtxTex){x1, y1, 0.5f, u1, v1};
    v[3] = (VtxTex){x0, y0, 0.5f, u0, v0};
    v[4] = (VtxTex){x1, y1, 0.5f, u1, v1};
    v[5] = (VtxTex){x0, y1, 0.5f, u0, v1};
}

static void sc_texture_upload(void)
{
    begin_test("S12 TEXTURA RGBA8 64X64");
    Uint8 data[64 * 64 * 4];
    for (int y = 0; y < 64; y++) {
        for (int x = 0; x < 64; x++) {
            Uint8 *p = data + (y * 64 + x) * 4;
            p[0] = (Uint8)(x * 4);
            p[1] = (Uint8)(y * 4);
            p[2] = 128;
            p[3] = 255;
        }
    }
    SDL_GPUTexture *tex = mk_tex(64, 64, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1, data, sizeof(data));
    SDL_GPUGraphicsPipeline *p = tex_pipe(g_tex_fs, false);
    VtxTex v[6];
    tex_quad_verts(v, -1, -1, 1, 1, 0, 0, 1, 1);
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!tex || !p || !vb || !rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    SDL_GPUTextureSamplerBinding tb = {tex, g_samp_nearest};
    SDL_BindGPUFragmentSamplers(rp, 0, &tb, 1);
    push_mvp(cb, 0, 0, 1, 1);
    push_tint(cb, 1, 1, 1, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        /* píxel (x,y) del RT -> texel (x/2, y/2): color (x/2*4, y/2*4, 128) */
        const int pts[3][2] = {{32, 32}, {96, 32}, {40, 100}};
        for (int i = 0; i < 3; i++) {
            int x = pts[i][0], y = pts[i][1];
            if (!near_px(img, RT_W, x, y, (x / 2) * 4, (y / 2) * 4, 128, 6)) {
                char s[24];
                getrgb(img, x, y, s);
                fail("texel en (%d,%d): %s, esperado (%d,%d,128): giro/tiling incorrecto", x, y, s, (x / 2) * 4, (y / 2) * 4);
            }
        }
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUTexture(S.dev, tex);
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_filter_wrap(void)
{
    Uint8 data[2 * 1 * 4] = {255, 0, 0, 255, 0, 0, 255, 255};   /* rojo | azul */
    SDL_GPUGraphicsPipeline *p = tex_pipe(g_tex_fs, false);
    SDL_GPUTexture *tex = mk_tex(2, 1, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1, data, sizeof(data));

    /* filtros: izquierda NEAREST, derecha LINEAR (mismo recorrido u:0..1 sobre 64 px) */
    begin_test("S13 FILTROS NEAREST/LINEAR");
    {
        SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
        VtxTex v[12];
        tex_quad_verts(v, -1, -1, 0, 1, 0, 0, 1, 1);
        tex_quad_verts(v + 6, 0, -1, 1, 1, 0, 0, 1, 1);
        SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
        if (p && tex && rt && vb) {
            SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
            SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
            SDL_BindGPUGraphicsPipeline(rp, p);
            SDL_GPUBufferBinding b = {vb, 0};
            SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
            push_mvp(cb, 0, 0, 1, 1);
            push_tint(cb, 1, 1, 1, 1);
            SDL_GPUTextureSamplerBinding t1 = {tex, g_samp_nearest};
            SDL_BindGPUFragmentSamplers(rp, 0, &t1, 1);
            SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
            SDL_GPUTextureSamplerBinding t2 = {tex, g_samp_linear};
            SDL_BindGPUFragmentSamplers(rp, 0, &t2, 1);
            SDL_DrawGPUPrimitives(rp, 6, 1, 6, 0);
            SDL_EndGPURenderPass(rp);
            submit_wait(cb);
            Uint8 *img = download_rt(rt, RT_W, RT_H);
            if (img) {
                CK(near_px(img, RT_W, 20, 64, 255, 0, 0, 6), "nearest: izquierda debe ser rojo");
                CK(near_px(img, RT_W, 44, 64, 0, 0, 255, 6), "nearest: derecha debe ser azul");
                CK(near_px(img, RT_W, 96, 64, 127, 0, 127, 40), "linear: el centro debe ser mezcla");
                SDL_free(img);
            }
            S.cur->thumb = rt;
        }
        SDL_ReleaseGPUBuffer(S.dev, vb);
    }

    /* wrap: tres franjas con REPEAT, MIRROR, CLAMP; u va de 0 a 2 */
    SDL_GPUSamplerAddressMode modes[3] = {SDL_GPU_SAMPLERADDRESSMODE_REPEAT, SDL_GPU_SAMPLERADDRESSMODE_MIRRORED_REPEAT, SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE};
    const char *mn[3] = {"REPEAT", "MIRROR", "CLAMP"};
    /* en u=1.25: [rojo, azul, azul]; en u=1.75: [azul, rojo, azul] */
    const int e125[3][3] = {{255, 0, 0}, {0, 0, 255}, {0, 0, 255}};
    const int e175[3][3] = {{0, 0, 255}, {255, 0, 0}, {0, 0, 255}};
    for (int m = 0; m < 3; m++) {
        begin_test("S14 WRAP %s", mn[m]);
        SDL_GPUSampler *sm = mk_sampler(SDL_GPU_FILTER_NEAREST, SDL_GPU_SAMPLERMIPMAPMODE_NEAREST, modes[m]);
        SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
        VtxTex v[6];
        tex_quad_verts(v, -1, -1, 1, 1, 0, 0, 2, 1);
        SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
        if (p && tex && rt && vb && sm) {
            SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
            SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
            SDL_BindGPUGraphicsPipeline(rp, p);
            SDL_GPUBufferBinding b = {vb, 0};
            SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
            push_mvp(cb, 0, 0, 1, 1);
            push_tint(cb, 1, 1, 1, 1);
            SDL_GPUTextureSamplerBinding t1 = {tex, sm};
            SDL_BindGPUFragmentSamplers(rp, 0, &t1, 1);
            SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
            SDL_EndGPURenderPass(rp);
            submit_wait(cb);
            Uint8 *img = download_rt(rt, RT_W, RT_H);
            if (img) {
                /* el RT mide 128: u=0.25 -> x=16, u=1.25 -> x=80, u=1.75 -> x=112 */
                CK(near_px(img, RT_W, 16, 64, 255, 0, 0, 8), "u=0.25 debe ser rojo");
                CK(near_px(img, RT_W, 80, 64, e125[m][0], e125[m][1], e125[m][2], 8), "u=1.25 incorrecto");
                CK(near_px(img, RT_W, 112, 64, e175[m][0], e175[m][1], e175[m][2], 8), "u=1.75 incorrecto");
                SDL_free(img);
            }
            S.cur->thumb = rt;
        }
        SDL_ReleaseGPUBuffer(S.dev, vb);
        SDL_ReleaseGPUSampler(S.dev, sm);
    }
    SDL_ReleaseGPUTexture(S.dev, tex);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_mipmaps(void)
{
    begin_test("S15 MIPMAPS POR NIVEL");
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ti.width = 64;
    ti.height = 64;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 4;
    ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture *tex = SDL_CreateGPUTexture(S.dev, &ti);
    if (!tex) {
        fail("CreateTexture: %s", SDL_GetError());
        return;
    }
    const Uint8 colors[4][4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 0, 255}};
    for (Uint32 l = 0; l < 4; l++) {
        Uint32 sz = 64u >> l;
        SDL_GPUTransferBufferCreateInfo tbi = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, sz * sz * 4, 0};
        SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(S.dev, &tbi);
        Uint8 *p = (Uint8 *)SDL_MapGPUTransferBuffer(S.dev, tb, false);
        for (Uint32 i = 0; i < sz * sz; i++) {
            SDL_memcpy(p + i * 4, colors[l], 4);
        }
        SDL_UnmapGPUTransferBuffer(S.dev, tb);
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
        SDL_GPUTextureTransferInfo src = {tb, 0, 0, 0};
        SDL_GPUTextureRegion dst;
        SDL_zero(dst);
        dst.texture = tex;
        dst.mip_level = l;
        dst.w = sz;
        dst.h = sz;
        dst.d = 1;
        SDL_UploadToGPUTexture(cp, &src, &dst, false);
        SDL_EndGPUCopyPass(cp);
        submit_wait(cb);
        SDL_ReleaseGPUTransferBuffer(S.dev, tb);
    }
    SDL_GPUSampler *sm = mk_sampler(SDL_GPU_FILTER_NEAREST, SDL_GPU_SAMPLERMIPMAPMODE_NEAREST, SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE);
    SDL_GPUGraphicsPipeline *p = tex_pipe(g_tex_fs, false);
    /* tres cuadrados con 64/8, 64/16, 64/32 texels por pixel -> niveles 3, 2, 1 */
    SDL_GPUBuffer *vb[3];
    const float cx[3] = {-0.7f, -0.2f, 0.45f};
    const float sizepx[3] = {8, 16, 32};
    for (int i = 0; i < 3; i++) {
        VtxTex v[6];
        tex_quad_verts(v, cx[i] - sizepx[i] / 128.0f, -sizepx[i] / 128.0f, cx[i] + sizepx[i] / 128.0f, sizepx[i] / 128.0f, 0, 0, 1, 1);
        vb[i] = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    }
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (p && sm && rt && vb[0] && vb[1] && vb[2]) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
        SDL_BindGPUGraphicsPipeline(rp, p);
        push_mvp(cb, 0, 0, 1, 1);
        push_tint(cb, 1, 1, 1, 1);
        SDL_GPUTextureSamplerBinding t1 = {tex, sm};
        SDL_BindGPUFragmentSamplers(rp, 0, &t1, 1);
        for (int i = 0; i < 3; i++) {
            SDL_GPUBufferBinding b = {vb[i], 0};
            SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
            SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
        }
        SDL_EndGPURenderPass(rp);
        submit_wait(cb);
        Uint8 *img = download_rt(rt, RT_W, RT_H);
        if (img) {
            const char want[3] = {'y', 'b', 'g'};   /* nivel 3 amarillo, 2 azul, 1 verde */
            for (int i = 0; i < 3; i++) {
                int px = (int)((cx[i] + 1.0f) * 64.0f);
                CKDOM(img, px, 64, want[i], "nivel de mip");
            }
            SDL_free(img);
        }
        S.cur->thumb = rt;
    }
    for (int i = 0; i < 3; i++) {
        SDL_ReleaseGPUBuffer(S.dev, vb[i]);
    }
    SDL_ReleaseGPUSampler(S.dev, sm);
    SDL_ReleaseGPUTexture(S.dev, tex);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_two_samplers(void)
{
    begin_test("S16 DOS SAMPLERS (SLOTS 0/1)");
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_tex_vs;
    c.fs = g_tex2_fs;
    c.layout = 3;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    Uint8 red[4] = {255, 0, 0, 255}, blue[4] = {0, 0, 255, 255};
    SDL_GPUTexture *t0 = mk_tex(1, 1, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1, red, 4);
    SDL_GPUTexture *t1 = mk_tex(1, 1, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1, blue, 4);
    VtxTex v[6];
    tex_quad_verts(v, -1, -1, 1, 1, 0, 0, 1, 1);
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (p && t0 && t1 && vb && rt) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
        SDL_BindGPUGraphicsPipeline(rp, p);
        SDL_GPUBufferBinding b = {vb, 0};
        SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
        push_mvp(cb, 0, 0, 1, 1);
        SDL_GPUTextureSamplerBinding tb[2] = {{t0, g_samp_nearest}, {t1, g_samp_nearest}};
        SDL_BindGPUFragmentSamplers(rp, 0, tb, 2);
        SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
        SDL_EndGPURenderPass(rp);
        submit_wait(cb);
        Uint8 *img = download_rt(rt, RT_W, RT_H);
        if (img) {
            /* tex0*0.75 + tex1*0.25 = (191, 0, 64) */
            if (!near_px(img, RT_W, 64, 64, 191, 0, 64, 8)) {
                char s[24];
                getrgb(img, 64, 64, s);
                fail("orden de samplers: %s, esperado (191,0,64)", s);
            }
            SDL_free(img);
        }
        S.cur->thumb = rt;
    }
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUTexture(S.dev, t0);
    SDL_ReleaseGPUTexture(S.dev, t1);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

/* ---------- matriz de formatos de textura ---------- */

static Uint16 f2h(float f)
{
    union { float f; Uint32 u; } x = {f};
    Uint32 s = (x.u >> 16) & 0x8000u;
    int e = (int)((x.u >> 23) & 0xFF) - 127 + 15;
    Uint32 m = (x.u >> 13) & 0x3FFu;
    if (e <= 0) {
        return (Uint16)s;
    }
    if (e >= 31) {
        return (Uint16)(s | 0x7C00u);
    }
    return (Uint16)(s | ((Uint32)e << 10) | m);
}

typedef struct FmtCase
{
    const char *name;
    SDL_GPUTextureFormat fmt;
    int bytes;                     /* bytes por texel (por bloque 4x4 si bc) */
    int exp[4];                    /* RGBA esperado en bytes del RT */
    int tol;
    void (*fill)(Uint8 *dst);
} FmtCase;

/* texel de referencia: (0.8, 0.4, 0.2, 1.0) = (204,102,51,255) */
static void fl_r8(Uint8 *d) { d[0] = 204; }
static void fl_a8(Uint8 *d) { d[0] = 204; }
static void fl_rg8(Uint8 *d) { d[0] = 204; d[1] = 102; }
static void fl_rgba8(Uint8 *d) { d[0] = 204; d[1] = 102; d[2] = 51; d[3] = 255; }
static void fl_bgra8(Uint8 *d) { d[0] = 51; d[1] = 102; d[2] = 204; d[3] = 255; }
static void fl_565(Uint8 *d) { Uint16 v = (Uint16)((6u << 11) | (25u << 5) | 25u); SDL_memcpy(d, &v, 2); }
static void fl_r16(Uint8 *d) { Uint16 v = 52428; SDL_memcpy(d, &v, 2); }
static void fl_rg16(Uint8 *d) { Uint16 v[2] = {52428, 26214}; SDL_memcpy(d, v, 4); }
static void fl_rgba16(Uint8 *d) { Uint16 v[4] = {52428, 26214, 13107, 65535}; SDL_memcpy(d, v, 8); }
static void fl_r16f(Uint8 *d) { Uint16 v = f2h(0.8f); SDL_memcpy(d, &v, 2); }
static void fl_rg16f(Uint8 *d) { Uint16 v[2] = {f2h(0.8f), f2h(0.4f)}; SDL_memcpy(d, v, 4); }
static void fl_rgba16f(Uint8 *d) { Uint16 v[4] = {f2h(0.8f), f2h(0.4f), f2h(0.2f), f2h(1.0f)}; SDL_memcpy(d, v, 8); }
static void fl_r32f(Uint8 *d) { float v = 0.8f; SDL_memcpy(d, &v, 4); }
static void fl_rg32f(Uint8 *d) { float v[2] = {0.8f, 0.4f}; SDL_memcpy(d, v, 8); }
static void fl_rgba32f(Uint8 *d) { float v[4] = {0.8f, 0.4f, 0.2f, 1.0f}; SDL_memcpy(d, v, 16); }
static void fl_snorm8(Uint8 *d) { d[0] = 102; }
static void fl_bc1(Uint8 *d) { d[0] = 0x26; d[1] = 0xCB; d[2] = 0x26; d[3] = 0xCB; d[4] = d[5] = d[6] = d[7] = 0; }

static const FmtCase kFmts[] = {
    {"R8_UNORM", SDL_GPU_TEXTUREFORMAT_R8_UNORM, 1, {204, 0, 0, 255}, 8, fl_r8},
    {"A8_UNORM", SDL_GPU_TEXTUREFORMAT_A8_UNORM, 1, {0, 0, 0, 204}, 8, fl_a8},
    {"R8G8_UNORM", SDL_GPU_TEXTUREFORMAT_R8G8_UNORM, 2, {204, 102, 0, 255}, 8, fl_rg8},
    {"R8G8B8A8_UNORM", SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4, {204, 102, 51, 255}, 4, fl_rgba8},
    {"B8G8R8A8_UNORM", SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM, 4, {204, 102, 51, 255}, 4, fl_bgra8},
    {"R8G8B8A8_SRGB", SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB, 4, {154, 34, 8, 255}, 12, fl_rgba8},
    {"B5G6R5_UNORM", SDL_GPU_TEXTUREFORMAT_B5G6R5_UNORM, 2, {205, 101, 49, 255}, 12, fl_565},
    {"R16_UNORM", SDL_GPU_TEXTUREFORMAT_R16_UNORM, 2, {204, 0, 0, 255}, 8, fl_r16},
    {"R16G16_UNORM", SDL_GPU_TEXTUREFORMAT_R16G16_UNORM, 4, {204, 102, 0, 255}, 8, fl_rg16},
    {"R16G16B16A16_UNORM", SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UNORM, 8, {204, 102, 51, 255}, 8, fl_rgba16},
    {"R16_FLOAT", SDL_GPU_TEXTUREFORMAT_R16_FLOAT, 2, {204, 0, 0, 255}, 8, fl_r16f},
    {"R16G16_FLOAT", SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT, 4, {204, 102, 0, 255}, 8, fl_rg16f},
    {"R16G16B16A16_FLOAT", SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, 8, {204, 102, 51, 255}, 8, fl_rgba16f},
    {"R32_FLOAT", SDL_GPU_TEXTUREFORMAT_R32_FLOAT, 4, {204, 0, 0, 255}, 8, fl_r32f},
    {"R32G32_FLOAT", SDL_GPU_TEXTUREFORMAT_R32G32_FLOAT, 8, {204, 102, 0, 255}, 8, fl_rg32f},
    {"R32G32B32A32_FLOAT", SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT, 16, {204, 102, 51, 255}, 8, fl_rgba32f},
    {"R8_SNORM", SDL_GPU_TEXTUREFORMAT_R8_SNORM, 1, {204, 0, 0, 255}, 10, fl_snorm8},
    {"BC1_RGBA_UNORM", SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM, 8, {205, 101, 49, 255}, 12, fl_bc1},
};

static void sc_formats(void)
{
    SDL_GPUGraphicsPipeline *p = tex_pipe(g_tex_fs, false);
    VtxTex v[6];
    tex_quad_verts(v, -1, -1, 1, 1, 0, 0, 1, 1);
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    for (unsigned i = 0; i < SDL_arraysize(kFmts); i++) {
        const FmtCase *f = &kFmts[i];
#ifdef SUITE_REVIEW
        if (!SDL_strstr(f->name, "R8G8_") && !SDL_strstr(f->name, "R16G16_") && !SDL_strstr(f->name, "R32G32_") &&
            !SDL_strstr(f->name, "B5G6R5")) {
            continue;   /* revisión: solo los formatos que fallaron antes */
        }
#endif
        begin_test("FMT %s", f->name);
        if (!SDL_GPUTextureSupportsFormat(S.dev, f->fmt, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
            fail("el driver dice que no lo soporta");
            continue;
        }
        Uint8 data[16 * 16];
        SDL_zero(data);
        int texel_bytes = f->bytes;
        int n = (f->fmt == SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM) ? 1 : 16;   /* 4x4 texels (o un bloque) */
        for (int k = 0; k < n; k++) {
            f->fill(data + k * texel_bytes);
        }
        SDL_GPUTexture *tex = mk_tex(4, 4, f->fmt, 1, data, (Uint32)(n * texel_bytes));
        SDL_GPUTexture *rt = mk_rt(16, 16, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
        if (!tex || !rt || !p || !vb) {
            continue;
        }
        S.cur->thumb = rt;
        S.cur->has_exp = true;
        S.cur->exp[0] = (Uint8)f->exp[0];
        S.cur->exp[1] = (Uint8)f->exp[1];
        S.cur->exp[2] = (Uint8)f->exp[2];
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 0);
        SDL_BindGPUGraphicsPipeline(rp, p);
        SDL_GPUBufferBinding b = {vb, 0};
        SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
        push_mvp(cb, 0, 0, 1, 1);
        push_tint(cb, 1, 1, 1, 1);
        SDL_GPUTextureSamplerBinding t1 = {tex, g_samp_nearest};
        SDL_BindGPUFragmentSamplers(rp, 0, &t1, 1);
        SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
        SDL_EndGPURenderPass(rp);
        submit_wait(cb);
        Uint8 *img = download_rt(rt, 16, 16);
        if (img) {
            int r, g, b2, a;
            px_get(img, 16, 8, 8, &r, &g, &b2, &a);
            bool ok = SDL_abs(r - f->exp[0]) <= f->tol && SDL_abs(g - f->exp[1]) <= f->tol &&
                      SDL_abs(b2 - f->exp[2]) <= f->tol && SDL_abs(a - f->exp[3]) <= f->tol;
            if (!ok) {
                fail("hay (%d,%d,%d,%d), esperado (%d,%d,%d,%d)", r, g, b2, a, f->exp[0], f->exp[1], f->exp[2], f->exp[3]);
            }
            SDL_free(img);
        }
        SDL_ReleaseGPUTexture(S.dev, tex);
    }
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

/* ---------- estados ---------- */

static void sc_blend(void)
{
    begin_test("S17 BLEND ALFA");
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    SDL_GPUGraphicsPipeline *opaque = mk_pipe(&c);
    c.blend = true;
    c.sfac = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    c.dfac = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    c.bop = SDL_GPU_BLENDOP_ADD;
    SDL_GPUGraphicsPipeline *alpha = mk_pipe(&c);
    c.sfac = SDL_GPU_BLENDFACTOR_ONE;
    c.dfac = SDL_GPU_BLENDFACTOR_ONE;
    SDL_GPUGraphicsPipeline *add = mk_pipe(&c);
    Vtx v[6];
    const float x0[3] = {-1, -1, -1};
    (void)x0;
    v[0] = (Vtx){-1, -1, 0.5f, 1, 1, 1, 1};
    v[1] = (Vtx){1, -1, 0.5f, 1, 1, 1, 1};
    v[2] = (Vtx){1, 1, 0.5f, 1, 1, 1, 1};
    v[3] = (Vtx){-1, -1, 0.5f, 1, 1, 1, 1};
    v[4] = (Vtx){1, 1, 0.5f, 1, 1, 1, 1};
    v[5] = (Vtx){-1, 1, 0.5f, 1, 1, 1, 1};
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!opaque || !alpha || !add || !vb || !rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    /* mitad izquierda: verde opaco + rojo alfa 0.5 -> (128,128,0); mitad derecha: (0.7,0,0)+(0.5,0,0) aditivo -> 255 */
    SDL_BindGPUGraphicsPipeline(rp, opaque);
    push_mvp(cb, -0.5f, 0, 0.5f, 1);
    push_tint(cb, 0, 1, 0, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_BindGPUGraphicsPipeline(rp, alpha);
    push_tint(cb, 1, 0, 0, 0.5f);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_BindGPUGraphicsPipeline(rp, opaque);
    push_mvp(cb, 0.5f, 0, 0.5f, 1);
    push_tint(cb, 0.7f, 0, 0, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_BindGPUGraphicsPipeline(rp, add);
    push_tint(cb, 0.5f, 0, 0, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        CK(near_px(img, RT_W, 32, 64, 128, 128, 0, 6), "mezcla alfa incorrecta");
        CK(near_px(img, RT_W, 96, 64, 255, 0, 0, 4), "mezcla aditiva incorrecta");
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, opaque);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, alpha);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, add);
}

static SDL_GPUTexture *mk_depth(Uint32 w, Uint32 h, SDL_GPUTextureFormat f)
{
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = f;
    ti.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    ti.width = w;
    ti.height = h;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture *t = SDL_CreateGPUTexture(S.dev, &ti);
    if (!t) {
        fail("CreateTexture(depth): %s", SDL_GetError());
    }
    return t;
}

static void depth_scene_ex(const char *name, const char *mem_hint, SDL_GPUTextureFormat dfmt, bool test, SDL_GPUCompareOp cmp, bool clear_depth)
{
    begin_test("%s", name);
    SDL_SetHint("SDL_GPU_GX2_RT_MEMORY", mem_hint);
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    c.depth_test = test;
    c.depth_write = test;
    c.dcmp = cmp;
    c.has_depth = true;
    c.dfmt = dfmt;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    /* dos cuadrados solapados: A (verde, lejos z=0.8) y B (rojo, cerca z=0.3), dibujados B primero y luego A */
    Vtx v[12];
    const float z[2] = {0.3f, 0.8f};
    const float cx[2] = {0.15f, -0.15f};
    const float col[2][3] = {{1, 0, 0}, {0, 1, 0}};
    for (int i = 0; i < 2; i++) {
        float x0 = cx[i] - 0.5f, x1 = cx[i] + 0.5f;
        v[i * 6 + 0] = (Vtx){x0, -0.5f, z[i], col[i][0], col[i][1], col[i][2], 1};
        v[i * 6 + 1] = (Vtx){x1, -0.5f, z[i], col[i][0], col[i][1], col[i][2], 1};
        v[i * 6 + 2] = (Vtx){x1, 0.5f, z[i], col[i][0], col[i][1], col[i][2], 1};
        v[i * 6 + 3] = (Vtx){x0, -0.5f, z[i], col[i][0], col[i][1], col[i][2], 1};
        v[i * 6 + 4] = (Vtx){x1, 0.5f, z[i], col[i][0], col[i][1], col[i][2], 1};
        v[i * 6 + 5] = (Vtx){x0, 0.5f, z[i], col[i][0], col[i][1], col[i][2], 1};
    }
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    SDL_GPUTexture *dt = mk_depth(RT_W, RT_H, dfmt);
    if (!p || !vb || !rt || !dt) {
        SDL_SetHint("SDL_GPU_GX2_RT_MEMORY", NULL);
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = rt;
    ct.clear_color = (SDL_FColor){0, 0, 0, 1};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo dti;
    SDL_zero(dti);
    dti.texture = dt;
    dti.clear_depth = 1.0f;
    dti.load_op = clear_depth ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_DONT_CARE;
    dti.store_op = SDL_GPU_STOREOP_DONT_CARE;
    dti.stencil_load_op = clear_depth ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_DONT_CARE;
    dti.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, &dti);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    push_mvp(cb, 0, 0, 1, 1);
    push_tint(cb, 1, 1, 1, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);    /* rojo cerca primero */
    SDL_DrawGPUPrimitives(rp, 6, 1, 6, 0);    /* verde lejos después: no debe tapar al rojo */
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        if (test && cmp != SDL_GPU_COMPAREOP_ALWAYS) {
            CKDOM(img, 72, 64, 'r', "solape: el cercano (rojo) debe ganar");
        } else {
            CKDOM(img, 72, 64, 'g', "sin test efectivo: gana el ultimo dibujado (verde)");
        }
        CKDOM(img, 40, 64, 'g', "parte visible del lejano (verde)");
        CKDOM(img, 100, 64, 'r', "parte solo del cercano (rojo)");
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUTexture(S.dev, dt);
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
    SDL_SetHint("SDL_GPU_GX2_RT_MEMORY", NULL);
}

static void depth_scene(const char *name, const char *mem_hint, SDL_GPUTextureFormat dfmt)
{
    depth_scene_ex(name, mem_hint, dfmt, true, SDL_GPU_COMPAREOP_LESS, true);
}

static void sc_depth(void)
{
    /* diagnóstico: depth adjunto sin test (debe verse como una escena sin profundidad: gana el último dibujado = verde) */
    depth_scene_ex("D1 DEPTH ADJUNTO SIN TEST", "auto", SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT, false, SDL_GPU_COMPAREOP_ALWAYS, true);
    depth_scene_ex("D2 TEST ALWAYS (CON CLEAR)", "auto", SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT, true, SDL_GPU_COMPAREOP_ALWAYS, true);
#ifdef SUITE_REVIEW
    depth_scene("R1 PROFUNDIDAD D16 (SIN VERIFICAR)", "auto", SDL_GPU_TEXTUREFORMAT_D16_UNORM);
    depth_scene("R2 PROFUNDIDAD D24S8 AUTO (CONTROL)", "auto", SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT);
    return;
#endif
    depth_scene("S18 PROFUNDIDAD D24S8 AUTO", "auto", SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT);
    depth_scene("S19 PROFUNDIDAD RT EN MEM1", "mem1", SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT);
    depth_scene("S20 PROFUNDIDAD RT EN MEM2", "mem2", SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT);
    depth_scene("S21 PROFUNDIDAD D32F", "auto", SDL_GPU_TEXTUREFORMAT_D32_FLOAT);
}

static void sc_stencil(void)
{
    begin_test("S22 STENCIL (REF Y MASCARA)");
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    c.has_depth = true;
    c.dfmt = SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT;
    c.stencil = true;
    c.smask_c = 0xFF;
    c.smask_w = 0xFF;
    c.sfront = (SDL_GPUStencilOpState){SDL_GPU_STENCILOP_KEEP, SDL_GPU_STENCILOP_REPLACE, SDL_GPU_STENCILOP_KEEP, SDL_GPU_COMPAREOP_ALWAYS};
    SDL_GPUGraphicsPipeline *mask = mk_pipe(&c);
    c.sfront = (SDL_GPUStencilOpState){SDL_GPU_STENCILOP_KEEP, SDL_GPU_STENCILOP_KEEP, SDL_GPU_STENCILOP_KEEP, SDL_GPU_COMPAREOP_EQUAL};
    SDL_GPUGraphicsPipeline *test = mk_pipe(&c);
    Vtx v[6];
    v[0] = (Vtx){-1, -1, 0.5f, 1, 1, 1, 1};
    v[1] = (Vtx){1, -1, 0.5f, 1, 1, 1, 1};
    v[2] = (Vtx){1, 1, 0.5f, 1, 1, 1, 1};
    v[3] = (Vtx){-1, -1, 0.5f, 1, 1, 1, 1};
    v[4] = (Vtx){1, 1, 0.5f, 1, 1, 1, 1};
    v[5] = (Vtx){-1, 1, 0.5f, 1, 1, 1, 1};
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    SDL_GPUTexture *dt = mk_depth(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT);
    if (!mask || !test || !vb || !rt || !dt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = rt;
    ct.clear_color = (SDL_FColor){0, 0, 0, 1};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo dti;
    SDL_zero(dti);
    dti.texture = dt;
    dti.clear_depth = 1.0f;
    dti.load_op = SDL_GPU_LOADOP_CLEAR;
    dti.store_op = SDL_GPU_STOREOP_DONT_CARE;
    dti.stencil_load_op = SDL_GPU_LOADOP_CLEAR;
    dti.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    dti.clear_stencil = 0;
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, &dti);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    SDL_BindGPUGraphicsPipeline(rp, mask);
    SDL_SetGPUStencilReference(rp, 1);
    push_mvp(cb, 0, 0, 0.4f, 0.4f);            /* máscara: cuadrado central, verde */
    push_tint(cb, 0, 1, 0, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_BindGPUGraphicsPipeline(rp, test);
    SDL_SetGPUStencilReference(rp, 1);
    push_mvp(cb, 0, 0, 1, 1);                  /* pantalla completa, roja, solo donde stencil == 1 */
    push_tint(cb, 1, 0, 0, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        CKDOM(img, 64, 64, 'r', "dentro de la mascara debe verse el rojo");
        CKDOM(img, 8, 8, 'k', "fuera de la mascara debe quedar fondo");
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUTexture(S.dev, dt);
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, mask);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, test);
}

static void winding(const char *name, const char *hint, SDL_GPUCullMode cull, bool expectA, bool expectB)
{
    begin_test("%s", name);
    SDL_SetHint("SDL_GPU_GX2_FLIP_WINDING", hint);
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    c.cull = cull;
    c.front = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    /* A (izquierda): CCW visto en pantalla (y hacia abajo); B (derecha): CW */
    Vtx v[6] = {
        {-0.5f, -0.6f, 0.5f, 1, 1, 1, 1}, {-0.9f, 0.6f, 0.5f, 1, 1, 1, 1}, {-0.1f, 0.6f, 0.5f, 1, 1, 1, 1},
        {0.5f, -0.6f, 0.5f, 1, 1, 1, 1},  {0.9f, 0.6f, 0.5f, 1, 1, 1, 1},  {0.1f, 0.6f, 0.5f, 1, 1, 1, 1},
    };
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = NULL;
    Uint8 *img = draw_basic(p, vb, 6, &rt);
    if (img) {
        bool a = !dom(img, 32, 90, 'k');
        bool b = !dom(img, 96, 90, 'k');
        if (a != expectA || b != expectB) {
            fail("A(CCW en pantalla) %s, B(CW) %s; esperado A %s, B %s", a ? "visible" : "oculto", b ? "visible" : "oculto",
                 expectA ? "visible" : "oculto", expectB ? "visible" : "oculto");
        }
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
    SDL_SetHint("SDL_GPU_GX2_FLIP_WINDING", NULL);
}

static void sc_cull(void)
{
    winding("S23 CULL BACK (winding normal)", "0", SDL_GPU_CULLMODE_BACK, true, false);
    winding("S24 CULL BACK (winding invertido)", "1", SDL_GPU_CULLMODE_BACK, false, true);
    winding("S25 CULL FRONT (winding normal)", "0", SDL_GPU_CULLMODE_FRONT, false, true);
    winding("S26 SIN CULL", "0", SDL_GPU_CULLMODE_NONE, true, true);
}

static void sc_viewport_scissor(void)
{
    begin_test("S27 VIEWPORT Y SCISSOR");
    SDL_GPUGraphicsPipeline *p = col_pipe();
    Vtx v[6];
    v[0] = (Vtx){-1, -1, 0.5f, 1, 1, 1, 1};
    v[1] = (Vtx){1, -1, 0.5f, 1, 1, 1, 1};
    v[2] = (Vtx){1, 1, 0.5f, 1, 1, 1, 1};
    v[3] = (Vtx){-1, -1, 0.5f, 1, 1, 1, 1};
    v[4] = (Vtx){1, 1, 0.5f, 1, 1, 1, 1};
    v[5] = (Vtx){-1, 1, 0.5f, 1, 1, 1, 1};
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!p || !vb || !rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    push_mvp(cb, 0, 0, 1, 1);
    push_tint(cb, 1, 0, 0, 1);
    /* viewport = cuarto superior-izquierdo, scissor recorta una franja */
    SDL_GPUViewport vp = {0, 0, 64, 64, 0, 1};
    SDL_SetGPUViewport(rp, &vp);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_GPUViewport vp2 = {64, 64, 64, 64, 0, 1};
    SDL_SetGPUViewport(rp, &vp2);
    SDL_Rect sc = {64, 64, 64, 20};
    SDL_SetGPUScissor(rp, &sc);
    push_tint(cb, 0, 1, 0, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        CKDOM(img, 32, 32, 'r', "viewport sup-izq: debe estar rojo");
        CKDOM(img, 96, 32, 'k', "fuera del viewport sup-der: fondo");
        CKDOM(img, 32, 96, 'k', "fuera del viewport inf-izq: fondo");
        CKDOM(img, 96, 72, 'g', "dentro del scissor (franja): verde");
        CKDOM(img, 96, 110, 'k', "fuera del scissor: fondo");
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void prim_scene(const char *name, SDL_GPUPrimitiveType prim, const Vtx *v, Uint32 n, const char *point_hint, SDL_GPUFillMode fill,
                       void (*check)(const Uint8 *))
{
    begin_test("%s", name);
    SDL_SetHint("SDL_GPU_GX2_POINT_SIZE", point_hint);
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    c.prim = prim;
    c.fill = fill;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, n * (Uint32)sizeof(Vtx));
    SDL_GPUTexture *rt = NULL;
    Uint8 *img = draw_basic(p, vb, n, &rt);
    if (img) {
        check(img);
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
    SDL_SetHint("SDL_GPU_GX2_POINT_SIZE", NULL);
}

static bool any_lit(const Uint8 *img, int x0, int y0, int x1, int y1)
{
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            if (!dom(img, x, y, 'k')) {
                return true;
            }
        }
    }
    return false;
}

static void chk_strip(const Uint8 *img)
{
    CK(any_lit(img, 28, 28, 36, 36), "esquina del strip sin pintar");
    CK(any_lit(img, 92, 92, 100, 100), "esquina opuesta del strip sin pintar");
}

static void chk_line(const Uint8 *img)
{
    CK(any_lit(img, 60, 62, 68, 66), "la linea horizontal no se ve en el centro");
    CK(!any_lit(img, 60, 20, 68, 24), "pixeles pintados donde no hay linea");
}

static void chk_linestrip(const Uint8 *img)
{
    CK(any_lit(img, 20, 62, 36, 66) || any_lit(img, 20, 30, 40, 66), "el primer tramo no se ve");
}

static void chk_point1(const Uint8 *img)
{
    CK(any_lit(img, 63, 63, 65, 65), "el punto no se ve");
    CK(!any_lit(img, 70, 70, 80, 80), "el punto de tamano 1 ocupa demasiado");
}

static void chk_point9(const Uint8 *img)
{
    CK(any_lit(img, 63, 63, 65, 65), "el punto no se ve");
    CK(any_lit(img, 67, 63, 68, 65), "el punto de tamano 9 es mas pequeno (GX2SetPointSize no surte efecto)");
}

static void chk_wire(const Uint8 *img)
{
    CK(dom(img, 64, 80, 'k'), "wireframe: el interior debe quedar vacio");
    CK(any_lit(img, 20, 100, 110, 112), "wireframe: el borde no se ve");
}

static void sc_primitives(void)
{
    Vtx strip[4] = {
        {-0.5f, -0.5f, 0.5f, 1, 0, 0, 1}, {0.5f, -0.5f, 0.5f, 0, 1, 0, 1}, {-0.5f, 0.5f, 0.5f, 0, 0, 1, 1}, {0.5f, 0.5f, 0.5f, 1, 1, 0, 1},
    };
    Vtx line[2] = {{-0.8f, 0.0f, 0.5f, 1, 1, 1, 1}, {0.8f, 0.0f, 0.5f, 1, 1, 1, 1}};
    Vtx lstrip[3] = {{-0.7f, 0.0f, 0.5f, 1, 1, 1, 1}, {0.0f, -0.6f, 0.5f, 1, 1, 1, 1}, {0.7f, 0.0f, 0.5f, 1, 1, 1, 1}};
    Vtx pt[1] = {{0.0f, 0.0f, 0.5f, 1, 1, 1, 1}};
    prim_scene("S28 TRIANGLE STRIP", SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP, strip, 4, NULL, SDL_GPU_FILLMODE_FILL, chk_strip);
    prim_scene("S29 LINE LIST", SDL_GPU_PRIMITIVETYPE_LINELIST, line, 2, NULL, SDL_GPU_FILLMODE_FILL, chk_line);
    prim_scene("S30 LINE STRIP", SDL_GPU_PRIMITIVETYPE_LINESTRIP, lstrip, 3, NULL, SDL_GPU_FILLMODE_FILL, chk_linestrip);
    prim_scene("S31 PUNTO TAMANO 1", SDL_GPU_PRIMITIVETYPE_POINTLIST, pt, 1, "1", SDL_GPU_FILLMODE_FILL, chk_point1);
    prim_scene("S32 PUNTO TAMANO 9", SDL_GPU_PRIMITIVETYPE_POINTLIST, pt, 1, "9", SDL_GPU_FILLMODE_FILL, chk_point9);
    prim_scene("S33 WIREFRAME", SDL_GPU_PRIMITIVETYPE_TRIANGLELIST, kTri, 3, NULL, SDL_GPU_FILLMODE_LINE, chk_wire);
}

static void sc_mrt(void)
{
    begin_test("S34 MRT (2 TARGETS)");
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_mrt_fs;
    c.ncolor = 2;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    Vtx v[6];
    v[0] = (Vtx){-1, -1, 0.5f, 1, 1, 1, 1};
    v[1] = (Vtx){1, -1, 0.5f, 1, 1, 1, 1};
    v[2] = (Vtx){1, 1, 0.5f, 1, 1, 1, 1};
    v[3] = (Vtx){-1, -1, 0.5f, 1, 1, 1, 1};
    v[4] = (Vtx){1, 1, 0.5f, 1, 1, 1, 1};
    v[5] = (Vtx){-1, 1, 0.5f, 1, 1, 1, 1};
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt0 = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    SDL_GPUTexture *rt1 = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!p || !vb || !rt0 || !rt1) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPUColorTargetInfo ct[2];
    SDL_zero(ct);
    for (int i = 0; i < 2; i++) {
        ct[i].texture = i ? rt1 : rt0;
        ct[i].clear_color = (SDL_FColor){0, 0, 0, 1};
        ct[i].load_op = SDL_GPU_LOADOP_CLEAR;
        ct[i].store_op = SDL_GPU_STOREOP_STORE;
    }
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, ct, 2, NULL);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    push_mvp(cb, 0, 0, 1, 1);
    push_tint(cb, 0.2f, 0.4f, 0.6f, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *i0 = download_rt(rt0, RT_W, RT_H), *i1 = download_rt(rt1, RT_W, RT_H);
    if (i0 && i1) {
        CK(near_px(i0, RT_W, 64, 64, 51, 102, 153, 4), "target 0 incorrecto");
        CK(near_px(i1, RT_W, 64, 64, 0, 0, 0, 4), "target 1 incorrecto (debia ser negro = 1-blanco)");
    }
    SDL_free(i0);
    SDL_free(i1);
    S.cur->thumb = rt0;
    SDL_ReleaseGPUTexture(S.dev, rt1);
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_rt_chain(void)
{
    begin_test("S35 RT -> TEXTURA -> RT");
    /* 1) triángulo a RT1; 2) RT1 muestreada a RT2 con tex pipeline */
    SDL_GPUGraphicsPipeline *p1 = col_pipe();
    SDL_GPUBuffer *vb1 = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, kTri, sizeof(kTri));
    SDL_GPUTexture *rt1 = NULL;
    Uint8 *img1 = draw_basic(p1, vb1, 3, &rt1);
    SDL_free(img1);
    SDL_GPUGraphicsPipeline *p2 = tex_pipe(g_tex_fs, false);
    VtxTex v[6];
    tex_quad_verts(v, -1, -1, 1, 1, 0, 0, 1, 1);
    SDL_GPUBuffer *vb2 = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt2 = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (rt1 && p2 && vb2 && rt2) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPURenderPass *rp = begin_pass(cb, rt2, 0, 0, 0, 1);
        SDL_BindGPUGraphicsPipeline(rp, p2);
        SDL_GPUBufferBinding b = {vb2, 0};
        SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
        push_mvp(cb, 0, 0, 1, 1);
        push_tint(cb, 1, 1, 1, 1);
        SDL_GPUTextureSamplerBinding t1 = {rt1, g_samp_nearest};
        SDL_BindGPUFragmentSamplers(rp, 0, &t1, 1);
        SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
        SDL_EndGPURenderPass(rp);
        submit_wait(cb);
        Uint8 *img = download_rt(rt2, RT_W, RT_H);
        if (img) {
            CKDOM(img, 64, 36, 'r', "vertice superior (rojo)");
            CKDOM(img, 24, 100, 'g', "vertice inf-izq (verde)");
            CKDOM(img, 104, 100, 'b', "vertice inf-der (azul)");
            SDL_free(img);
        }
        S.cur->thumb = rt2;
    }
    SDL_ReleaseGPUTexture(S.dev, rt1);
    SDL_ReleaseGPUBuffer(S.dev, vb1);
    SDL_ReleaseGPUBuffer(S.dev, vb2);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p1);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p2);
}

static void sc_cycle_upload(void)
{
    begin_test("S36 BUFFER DINAMICO (CYCLE)");
    SDL_GPUGraphicsPipeline *p = col_pipe();
    SDL_GPUBufferCreateInfo bi = {SDL_GPU_BUFFERUSAGE_VERTEX, sizeof(kTri), 0};
    SDL_GPUBuffer *vb = SDL_CreateGPUBuffer(S.dev, &bi);
    SDL_GPUTransferBufferCreateInfo ti = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, sizeof(kTri), 0};
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(S.dev, &ti);
    SDL_GPUTexture *rt[8];
    for (int i = 0; i < 8; i++) {
        rt[i] = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    }
    if (!p || !vb || !tb) {
        return;
    }
    /* 8 pasadas seguidas SIN esperar a la GPU: el mismo buffer se reescribe con cycle=true cada vez */
    for (int i = 0; i < 8; i++) {
        Vtx v[3];
        SDL_memcpy(v, kTri, sizeof(v));
        for (int k = 0; k < 3; k++) {
            v[k].r = v[k].g = v[k].b = (float)(i + 1) / 8.0f;
        }
        void *m = SDL_MapGPUTransferBuffer(S.dev, tb, true);
        SDL_memcpy(m, v, sizeof(v));
        SDL_UnmapGPUTransferBuffer(S.dev, tb);
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
        SDL_GPUTransferBufferLocation src = {tb, 0};
        SDL_GPUBufferRegion dst = {vb, 0, sizeof(v)};
        SDL_UploadToGPUBuffer(cp, &src, &dst, true);
        SDL_EndGPUCopyPass(cp);
        SDL_GPURenderPass *rp = begin_pass(cb, rt[i], 0, 0, 0, 1);
        SDL_BindGPUGraphicsPipeline(rp, p);
        SDL_GPUBufferBinding b = {vb, 0};
        SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
        push_mvp(cb, 0, 0, 1, 1);
        push_tint(cb, 1, 1, 1, 1);
        SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0);
        SDL_EndGPURenderPass(rp);
        SDL_SubmitGPUCommandBuffer(cb);
    }
    SDL_WaitForGPUIdle(S.dev);
    for (int i = 0; i < 8; i++) {
        Uint8 *img = download_rt(rt[i], RT_W, RT_H);
        if (img) {
            int e = (int)((float)(i + 1) / 8.0f * 255.0f);
            int r, g, b, a;
            px_get(img, RT_W, 64, 80, &r, &g, &b, &a);
            /* el centro mezcla los tres vértices del mismo gris: debe ser ese gris */
            if (SDL_abs(r - e) > 8) {
                fail("pasada %d: gris %d, esperado %d (el buffer se piso con datos de otra pasada)", i, r, e);
            }
            SDL_free(img);
        }
    }
    S.cur->thumb = rt[7];
    for (int i = 0; i < 7; i++) {
        SDL_ReleaseGPUTexture(S.dev, rt[i]);
    }
    SDL_ReleaseGPUTransferBuffer(S.dev, tb);
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_copies(void)
{
    begin_test("S37 COPIAS (TEX, BUF, DESCARGA)");
    /* textura RGBA8 4x4: subir, copiar a otra textura, bajar y comparar exacto */
    Uint8 data[4 * 4 * 4];
    for (int i = 0; i < 64; i++) {
        data[i] = (Uint8)(i * 3 + 1);
    }
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ti.width = 4;
    ti.height = 4;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture *a = SDL_CreateGPUTexture(S.dev, &ti), *b = SDL_CreateGPUTexture(S.dev, &ti);
    SDL_GPUTransferBufferCreateInfo up = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, 64, 0}, dn = {SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, 64, 0};
    SDL_GPUTransferBuffer *tu = SDL_CreateGPUTransferBuffer(S.dev, &up), *td = SDL_CreateGPUTransferBuffer(S.dev, &dn);
    if (!a || !b || !tu || !td) {
        fail("recursos: %s", SDL_GetError());
        return;
    }
    void *m = SDL_MapGPUTransferBuffer(S.dev, tu, false);
    SDL_memcpy(m, data, 64);
    SDL_UnmapGPUTransferBuffer(S.dev, tu);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTextureTransferInfo src = {tu, 0, 0, 0};
    SDL_GPUTextureRegion ra = {a, 0, 0, 0, 0, 0, 4, 4, 1};
    SDL_UploadToGPUTexture(cp, &src, &ra, false);
    SDL_GPUTextureLocation la = {a, 0, 0, 0, 0, 0}, lb = {b, 0, 0, 0, 0, 0};
    SDL_CopyGPUTextureToTexture(cp, &la, &lb, 4, 4, 1, false);
    SDL_GPUTextureRegion rb = {b, 0, 0, 0, 0, 0, 4, 4, 1};
    SDL_GPUTextureTransferInfo dst = {td, 0, 4, 4};
    SDL_DownloadFromGPUTexture(cp, &rb, &dst);
    SDL_EndGPUCopyPass(cp);
    submit_wait(cb);
    Uint8 *out = (Uint8 *)SDL_MapGPUTransferBuffer(S.dev, td, false);
    if (out) {
        int bad = -1;
        for (int i = 0; i < 64; i++) {
            if (out[i] != data[i]) {
                bad = i;
                break;
            }
        }
        CK(bad < 0, "textura subir->copiar->bajar difiere en el byte %d (hay %d, esperado %d)", bad, bad >= 0 ? out[bad] : 0, bad >= 0 ? data[bad] : 0);
    }
    SDL_UnmapGPUTransferBuffer(S.dev, td);
    SDL_ReleaseGPUTexture(S.dev, a);
    SDL_ReleaseGPUTexture(S.dev, b);
    SDL_ReleaseGPUTransferBuffer(S.dev, tu);
    SDL_ReleaseGPUTransferBuffer(S.dev, td);

    begin_test("S38 BUFFER SUBIR/COPIAR/BAJAR");
    Uint8 bd[256];
    for (int i = 0; i < 256; i++) {
        bd[i] = (Uint8)(255 - i);
    }
    SDL_GPUBufferCreateInfo bi = {SDL_GPU_BUFFERUSAGE_VERTEX, 256, 0};
    SDL_GPUBuffer *b1 = SDL_CreateGPUBuffer(S.dev, &bi), *b2 = SDL_CreateGPUBuffer(S.dev, &bi);
    SDL_GPUTransferBufferCreateInfo u2 = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, 256, 0}, d2 = {SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, 256, 0};
    SDL_GPUTransferBuffer *tu2 = SDL_CreateGPUTransferBuffer(S.dev, &u2), *td2 = SDL_CreateGPUTransferBuffer(S.dev, &d2);
    if (!b1 || !b2 || !tu2 || !td2) {
        fail("recursos: %s", SDL_GetError());
        return;
    }
    m = SDL_MapGPUTransferBuffer(S.dev, tu2, false);
    SDL_memcpy(m, bd, 256);
    SDL_UnmapGPUTransferBuffer(S.dev, tu2);
    cb = SDL_AcquireGPUCommandBuffer(S.dev);
    cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTransferBufferLocation s2 = {tu2, 0};
    SDL_GPUBufferRegion r1 = {b1, 0, 256};
    SDL_UploadToGPUBuffer(cp, &s2, &r1, false);
    SDL_GPUBufferLocation l1 = {b1, 0}, l2 = {b2, 0};
    SDL_CopyGPUBufferToBuffer(cp, &l1, &l2, 256, false);
    SDL_GPUBufferRegion r2 = {b2, 0, 256};
    SDL_GPUTransferBufferLocation d3 = {td2, 0};
    SDL_DownloadFromGPUBuffer(cp, &r2, &d3);
    SDL_EndGPUCopyPass(cp);
    submit_wait(cb);
    out = (Uint8 *)SDL_MapGPUTransferBuffer(S.dev, td2, false);
    CK(out && SDL_memcmp(out, bd, 256) == 0, "buffer subir->copiar->bajar difiere");
    SDL_UnmapGPUTransferBuffer(S.dev, td2);
    SDL_ReleaseGPUBuffer(S.dev, b1);
    SDL_ReleaseGPUBuffer(S.dev, b2);
    SDL_ReleaseGPUTransferBuffer(S.dev, tu2);
    SDL_ReleaseGPUTransferBuffer(S.dev, td2);
}

static void sc_fences(void)
{
    begin_test("S39 FENCES");
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, 1, 0, 0, 1);
    SDL_EndGPURenderPass(rp);
    SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
    CK(f != NULL, "no hay fence");
    if (f) {
        Uint64 t0 = SDL_GetTicks();
        while (!SDL_QueryGPUFence(S.dev, f) && SDL_GetTicks() - t0 < 2000) {
            SDL_Delay(1);
        }
        CK(SDL_QueryGPUFence(S.dev, f), "el fence no se completa en 2 s");
        CK(SDL_WaitForGPUFences(S.dev, true, &f, 1), "WaitForFences falla");
        SDL_ReleaseGPUFence(S.dev, f);
    }
    CK(SDL_WaitForGPUIdle(S.dev), "WaitForGPUIdle falla");
    S.cur->thumb = rt;
}

static void expect_error(const char *label, bool failed_as_expected)
{
    begin_test("ERR %s", label);
    if (!failed_as_expected) {
        fail("debia fallar con un error explicito y no lo hizo");
        return;
    }
    const char *e = SDL_GetError();
    if (!e || !*e) {
        fail("fallo sin mensaje de error");
    } else if (!SDL_strstr(e, "GX2") && !SDL_strstr(e, "not supported")) {
        snprintf(S.cur->msg, sizeof(S.cur->msg), "msg: %.100s", e);
    } else {
        snprintf(S.cur->msg, sizeof(S.cur->msg), "%.150s", e);
    }
}

static void sc_errors(void)
{
    SDL_GPUComputePipelineCreateInfo ci;
    SDL_zero(ci);
    ci.format = SDL_GPU_SHADERFORMAT_PRIVATE;
    ci.code = (const Uint8 *)"x";
    ci.code_size = 1;
    ci.entrypoint = "main";
    ci.threadcount_x = ci.threadcount_y = ci.threadcount_z = 1;
    SDL_ClearError();
    SDL_GPUComputePipeline *cp = SDL_CreateGPUComputePipeline(S.dev, &ci);
    expect_error("COMPUTE PIPELINE", cp == NULL);

    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    ti.width = 16;
    ti.height = 16;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    ti.sample_count = SDL_GPU_SAMPLECOUNT_4;
    SDL_ClearError();
    SDL_GPUTexture *t = SDL_CreateGPUTexture(S.dev, &ti);
    expect_error("MSAA X4", t == NULL);

    SDL_GPUBufferCreateInfo bi = {SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ, 64, 0};
    SDL_ClearError();
    SDL_GPUBuffer *b = SDL_CreateGPUBuffer(S.dev, &bi);
    expect_error("STORAGE BUFFER", b == NULL);

    begin_test("ERR FORMATO BC7 NO SOPORTADO");
    CK(!SDL_GPUTextureSupportsFormat(S.dev, SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_SAMPLER),
       "BC7 no debe anunciarse como soportado");
    begin_test("ERR MSAA NO ANUNCIADO");
    CK(!SDL_GPUTextureSupportsSampleCount(S.dev, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SDL_GPU_SAMPLECOUNT_4), "MSAA x4 no debe anunciarse");
}

void scenes_init(void)
{
    begin_test("INIT SHADERS Y SAMPLERS");
    g_col_vs = mk_shader(col_gsh, col_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    g_col_fs = mk_shader(col_gsh, col_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    g_inst_vs = mk_shader(inst_gsh, inst_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    g_locs_vs = mk_shader(locs_gsh, locs_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    g_tex_vs = mk_shader(tex_gsh, tex_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    g_tex_fs = mk_shader(tex_gsh, tex_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
    g_tex2_fs = mk_shader(tex2_gsh, tex2_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 2, 0);
    g_multi_vs = mk_shader(multi_gsh, multi_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 2);
    g_multi_fs = mk_shader(multi_gsh, multi_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 2);
    g_mrt_fs = mk_shader(mrt_gsh, mrt_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    g_samp_nearest = mk_sampler(SDL_GPU_FILTER_NEAREST, SDL_GPU_SAMPLERMIPMAPMODE_NEAREST, SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE);
    g_samp_linear = mk_sampler(SDL_GPU_FILTER_LINEAR, SDL_GPU_SAMPLERMIPMAPMODE_NEAREST, SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE);
}

#include "scenes_ext.c"

void scenes_run_all(void)
{
#ifdef SUITE_EXT
    sc_clear();   /* calibra g_no_readback */
    scenes_run_ext();
    return;
#endif
#ifdef SUITE_REVIEW
    sc_clear();   /* calibra g_no_readback */
    sc_formats();
    sc_depth();
    return;
#endif
    sc_clear();
    sc_triangle();
    sc_indexed();
    sc_instances();
    sc_uniforms();
    sc_multi_ubo();
    sc_locs();
    sc_unorm8();
    sc_many_draws();
    sc_texture_upload();
    sc_filter_wrap();
    sc_mipmaps();
    sc_two_samplers();
    sc_formats();
    sc_blend();
    sc_depth();
    sc_stencil();
    sc_cull();
    sc_viewport_scissor();
    sc_primitives();
    sc_mrt();
    sc_rt_chain();
    sc_cycle_upload();
    sc_copies();
    sc_fences();
    scenes_run_ext();
    sc_errors();
}
