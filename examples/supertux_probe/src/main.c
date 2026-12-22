/* supertux_probe: checks, on the GX2 backend, the SDL_gpu features that a SuperTux video backend would use and that had not been
 * verified: gl_FragCoord, a loop with a run-time trip count that samples a texture, copying a render target to a texture and
 * sampling it, blend factors DST_COLOR/ZERO, ONE/ONE and SRC_ALPHA/ONE_MINUS_SRC_ALPHA, a mat3 uniform, and the sampler address
 * modes REPEAT / MIRRORED_REPEAT / CLAMP.
 * Every test draws into a 64x64 render target, reads it back and checks pixels. On the console the result is PASS / FAIL; in Cemu
 * (reading a render target back returns zeros there) the tests are marked "unverified" and you judge the thumbnails by eye.
 * The screen shows one thumbnail per test with a border: green = PASS, red = FAIL, grey = unverified. The log goes over UDP. */
#include <SDL3/SDL.h>
#include <whb/log.h>
#include <whb/log_udp.h>
#include "probe_shaders.h"

#define RT 64
#define NTEST 12

typedef struct { float x, y, u, v, r, g, b, a; } Vtx;
enum { Q_FULL, Q_UV2, Q_LEFT_RED, Q_RIGHT_BLUE, Q_MOD, Q_ADD, Q_ALPHA, Q_STATIC };

static SDL_GPUDevice *dev;
static SDL_GPUTextureFormat swap_fmt;

static void SDLCALL log_to_udp(void *ud, int category, SDL_LogPriority prio, const char *msg)
{
    (void)ud; (void)category; (void)prio;
    WHBLogPrintf("%s", msg);
}

static void quad(Vtx *v, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, float r, float g, float b, float a)
{   /* (x0,y0) bottom-left, (x1,y1) top-right in NDC (+Y up); uv (u0,v0) is the top-left corner */
    Vtx tl = {x0, y1, u0, v0, r, g, b, a}, tr = {x1, y1, u1, v0, r, g, b, a};
    Vtx br = {x1, y0, u1, v1, r, g, b, a}, bl = {x0, y0, u0, v1, r, g, b, a};
    v[0] = tl; v[1] = bl; v[2] = br; v[3] = tl; v[4] = br; v[5] = tr;
}

static SDL_GPUBuffer *make_vb(const Vtx *v, int n)
{
    SDL_GPUBufferCreateInfo bci = {SDL_GPU_BUFFERUSAGE_VERTEX, (Uint32)(n * sizeof(Vtx)), 0};
    SDL_GPUBuffer *b = SDL_CreateGPUBuffer(dev, &bci);
    SDL_GPUTransferBufferCreateInfo tci = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, bci.size, 0};
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(dev, &tci);
    void *m = SDL_MapGPUTransferBuffer(dev, tb, false);
    SDL_memcpy(m, v, bci.size);
    SDL_UnmapGPUTransferBuffer(dev, tb);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTransferBufferLocation src = {tb, 0};
    SDL_GPUBufferRegion dst = {b, 0, bci.size};
    SDL_UploadToGPUBuffer(cp, &src, &dst, false);
    SDL_EndGPUCopyPass(cp);
    SDL_SubmitGPUCommandBuffer(cb);
    SDL_WaitForGPUIdle(dev);
    SDL_ReleaseGPUTransferBuffer(dev, tb);
    return b;
}

static SDL_GPUTexture *make_tex(int w, int h, const Uint8 *rgba)
{   /* sampled texture, optionally filled */
    SDL_GPUTextureCreateInfo ti = {0};
    ti.type = SDL_GPU_TEXTURETYPE_2D; ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER; ti.width = w; ti.height = h; ti.layer_count_or_depth = 1; ti.num_levels = 1;
    SDL_GPUTexture *t = SDL_CreateGPUTexture(dev, &ti);
    SDL_GPUTransferBufferCreateInfo tci = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, (Uint32)(w * h * 4), 0};
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(dev, &tci);
    void *m = SDL_MapGPUTransferBuffer(dev, tb, false);
    SDL_memcpy(m, rgba, w * h * 4);
    SDL_UnmapGPUTransferBuffer(dev, tb);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTextureTransferInfo src = {tb, 0, (Uint32)w, (Uint32)h};
    SDL_GPUTextureRegion dst = {t, 0, 0, 0, 0, 0, (Uint32)w, (Uint32)h, 1};
    SDL_UploadToGPUTexture(cp, &src, &dst, false);
    SDL_EndGPUCopyPass(cp);
    SDL_SubmitGPUCommandBuffer(cb);
    SDL_WaitForGPUIdle(dev);
    SDL_ReleaseGPUTransferBuffer(dev, tb);
    return t;
}

static SDL_GPUTexture *make_rt(void)
{   /* render target that can also be sampled and copied */
    SDL_GPUTextureCreateInfo ti = {0};
    ti.type = SDL_GPU_TEXTURETYPE_2D; ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER; ti.width = RT; ti.height = RT;
    ti.layer_count_or_depth = 1; ti.num_levels = 1;
    return SDL_CreateGPUTexture(dev, &ti);
}

static bool read_rt(SDL_GPUTexture *t, Uint8 *out)
{
    SDL_GPUTransferBufferCreateInfo tci = {SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, RT * RT * 4, 0};
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(dev, &tci);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTextureRegion src = {t, 0, 0, 0, 0, 0, RT, RT, 1};
    SDL_GPUTextureTransferInfo dst = {tb, 0, RT, RT};
    SDL_DownloadFromGPUTexture(cp, &src, &dst);
    SDL_EndGPUCopyPass(cp);
    SDL_SubmitGPUCommandBuffer(cb);
    SDL_WaitForGPUIdle(dev);
    const Uint8 *m = (const Uint8 *)SDL_MapGPUTransferBuffer(dev, tb, false);
    bool ok = m != NULL;
    if (ok) {
        SDL_memcpy(out, m, RT * RT * 4);
        SDL_UnmapGPUTransferBuffer(dev, tb);
    }
    SDL_ReleaseGPUTransferBuffer(dev, tb);
    return ok;
}

/* ---------- pipelines ---------- */
typedef struct { SDL_GPUShader *vs, *fs; } Pair;

static Pair make_pair(const unsigned char *code, size_t len, int vs_ubo, int fs_samplers, int fs_ubo)
{
    SDL_GPUShaderCreateInfo sci = {0};
    sci.code = code; sci.code_size = len; sci.format = SDL_GPU_SHADERFORMAT_PRIVATE; sci.entrypoint = "main";
    Pair p;
    sci.stage = SDL_GPU_SHADERSTAGE_VERTEX; sci.num_uniform_buffers = vs_ubo; sci.num_samplers = 0;
    p.vs = SDL_CreateGPUShader(dev, &sci);
    sci.stage = SDL_GPU_SHADERSTAGE_FRAGMENT; sci.num_uniform_buffers = fs_ubo; sci.num_samplers = fs_samplers;
    p.fs = SDL_CreateGPUShader(dev, &sci);
    if (!p.vs || !p.fs) {
        SDL_Log("supertux_probe: shader creation failed: %s", SDL_GetError());
    }
    return p;
}

static SDL_GPUGraphicsPipeline *make_pipe(Pair p, SDL_GPUTextureFormat fmt, bool blend, SDL_GPUBlendFactor sf, SDL_GPUBlendFactor df)
{
    SDL_GPUVertexBufferDescription vbd = {0, sizeof(Vtx), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    SDL_GPUVertexAttribute va[3] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 0}, {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 8}, {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 16}};
    SDL_GPUColorTargetDescription ctd = {0};
    ctd.format = fmt;
    if (blend) {
        ctd.blend_state.enable_blend = true;
        ctd.blend_state.src_color_blendfactor = sf; ctd.blend_state.dst_color_blendfactor = df;
        ctd.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
        ctd.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE; ctd.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        ctd.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    }
    SDL_GPUGraphicsPipelineCreateInfo pci = {0};
    pci.vertex_shader = p.vs; pci.fragment_shader = p.fs;
    pci.vertex_input_state.vertex_buffer_descriptions = &vbd; pci.vertex_input_state.num_vertex_buffers = 1;
    pci.vertex_input_state.vertex_attributes = va; pci.vertex_input_state.num_vertex_attributes = 3;
    pci.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pci.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pci.target_info.color_target_descriptions = &ctd; pci.target_info.num_color_targets = 1;
    SDL_GPUGraphicsPipeline *g = SDL_CreateGPUGraphicsPipeline(dev, &pci);
    if (!g) {
        SDL_Log("supertux_probe: pipeline failed: %s", SDL_GetError());
    }
    return g;
}

/* ---------- running one pass ---------- */
typedef struct {
    SDL_GPUGraphicsPipeline *pipe;
    int quad;
    SDL_GPUTexture *tex; SDL_GPUSampler *smp;     /* optional */
    const float *vu; int vu_size;                 /* optional vertex uniform */
    const float *fu; int fu_size;                 /* optional fragment uniform */
} Draw;

static SDL_GPUBuffer *vb_static;

static void draw_pass(SDL_GPUTexture *target, float cr, float cg, float cb_, float ca, const Draw *d, int nd)
{
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GPUColorTargetInfo cti = {0};
    cti.texture = target; cti.load_op = SDL_GPU_LOADOP_CLEAR; cti.store_op = SDL_GPU_STOREOP_STORE;
    cti.clear_color = (SDL_FColor){cr, cg, cb_, ca};
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &cti, 1, NULL);
    SDL_GPUBufferBinding bb = {vb_static, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &bb, 1);
    for (int i = 0; i < nd; i++) {
        SDL_BindGPUGraphicsPipeline(rp, d[i].pipe);
        if (d[i].vu) { SDL_PushGPUVertexUniformData(cb, 0, d[i].vu, d[i].vu_size); }
        if (d[i].fu) { SDL_PushGPUFragmentUniformData(cb, 0, d[i].fu, d[i].fu_size); }
        if (d[i].tex) {
            SDL_GPUTextureSamplerBinding sb = {d[i].tex, d[i].smp};
            SDL_BindGPUFragmentSamplers(rp, 0, &sb, 1);
        }
        SDL_DrawGPUPrimitives(rp, 6, 1, d[i].quad * 6, 0);
    }
    SDL_EndGPURenderPass(rp);
    SDL_SubmitGPUCommandBuffer(cb);
    SDL_WaitForGPUIdle(dev);
}

/* ---------- checks ---------- */
enum { FAIL, PASS, UNVERIFIED };
typedef struct { const char *name; int status; SDL_GPUTexture *rt; } Result;
static Result res[NTEST];
static bool readback_ok = true;

static bool near_px(const Uint8 *img, int x, int y, int r, int g, int b, int tol)
{
    const Uint8 *p = img + (y * RT + x) * 4;
    return SDL_abs(p[0] - r) <= tol && SDL_abs(p[1] - g) <= tol && SDL_abs(p[2] - b) <= tol;
}

static void report(int i, const char *name, SDL_GPUTexture *rt, bool ok, const Uint8 *img, int x, int y)
{
    res[i].name = name; res[i].rt = rt;
    res[i].status = !readback_ok ? UNVERIFIED : (ok ? PASS : FAIL);
    const Uint8 *p = img + (y * RT + x) * 4;
    SDL_Log("supertux_probe: %-34s %s   (pixel %d,%d = %d,%d,%d,%d)", name,
            res[i].status == PASS ? "PASS" : res[i].status == FAIL ? "FAIL" : "unverified", x, y, p[0], p[1], p[2], p[3]);
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    WHBLogUdpInit();
    SDL_SetLogOutputFunction(log_to_udp, NULL);
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        return 1;
    }
#ifdef PROBE_CEMU
    SDL_SetHint("SDL_GPU_GX2_UBO_INVALIDATE", "perpush");   /* Cemu needs this; the console does not */
#endif
    dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_PRIVATE, false, "gx2");
    SDL_Window *win = SDL_CreateWindow("supertux_probe", 1280, 720, 0);
    if (!dev || !win || !SDL_ClaimWindowForGPUDevice(dev, win)) {
        SDL_Log("supertux_probe: setup failed: %s", SDL_GetError());
        return 1;
    }
    swap_fmt = SDL_GetGPUSwapchainTextureFormat(dev, win);
    SDL_Log("supertux_probe: start, driver = %s", SDL_GetGPUDeviceDriver(dev));

    /* geometry */
    Vtx sv[Q_STATIC * 6];
    quad(sv + Q_FULL * 6, -1, -1, 1, 1, 0, 0, 1, 1, 1, 1, 1, 1);
    quad(sv + Q_UV2 * 6, -1, -1, 1, 1, 0, 0, 2, 1, 1, 1, 1, 1);
    quad(sv + Q_LEFT_RED * 6, -1, -1, 0, 1, 0, 0, 1, 1, 1, 0, 0, 1);
    quad(sv + Q_RIGHT_BLUE * 6, 0, -1, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1);
    quad(sv + Q_MOD * 6, -1, -1, 1, 1, 0, 0, 1, 1, 1.0f, 0.5f, 0.0f, 1);
    quad(sv + Q_ADD * 6, -1, -1, 1, 1, 0, 0, 1, 1, 0.25f, 0.25f, 0.25f, 1);
    quad(sv + Q_ALPHA * 6, -1, -1, 1, 1, 0, 0, 1, 1, 1, 0, 0, 0.5f);
    vb_static = make_vb(sv, Q_STATIC * 6);

    /* shaders and pipelines (render targets are R8G8B8A8) */
    const SDL_GPUTextureFormat F = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    Pair p_color = make_pair(sh_color, sizeof(sh_color), 0, 0, 0);
    Pair p_frag = make_pair(sh_fragcoord, sizeof(sh_fragcoord), 0, 0, 0);
    Pair p_loop = make_pair(sh_loop, sizeof(sh_loop), 0, 1, 1);
    Pair p_tex = make_pair(sh_tex, sizeof(sh_tex), 0, 1, 0);
    Pair p_inv = make_pair(sh_invert, sizeof(sh_invert), 0, 1, 0);
    Pair p_mat3 = make_pair(sh_mat3, sizeof(sh_mat3), 1, 0, 0);
    SDL_GPUGraphicsPipeline *g_color = make_pipe(p_color, F, false, 0, 0);
    SDL_GPUGraphicsPipeline *g_frag = make_pipe(p_frag, F, false, 0, 0);
    SDL_GPUGraphicsPipeline *g_loop = make_pipe(p_loop, F, false, 0, 0);
    SDL_GPUGraphicsPipeline *g_tex = make_pipe(p_tex, F, false, 0, 0);
    SDL_GPUGraphicsPipeline *g_inv = make_pipe(p_inv, F, false, 0, 0);
    SDL_GPUGraphicsPipeline *g_mat3 = make_pipe(p_mat3, F, false, 0, 0);
    SDL_GPUGraphicsPipeline *g_mod = make_pipe(p_color, F, true, SDL_GPU_BLENDFACTOR_DST_COLOR, SDL_GPU_BLENDFACTOR_ZERO);
    SDL_GPUGraphicsPipeline *g_add = make_pipe(p_color, F, true, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDFACTOR_ONE);
    SDL_GPUGraphicsPipeline *g_alpha = make_pipe(p_color, F, true, SDL_GPU_BLENDFACTOR_SRC_ALPHA, SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA);

    /* textures and samplers */
    const Uint8 gray[4] = {128, 128, 128, 255};
    const Uint8 quadtex[16] = {255, 0, 0, 255,  0, 255, 0, 255,   0, 0, 255, 255,  255, 255, 0, 255};   /* red green / blue yellow */
    SDL_GPUTexture *t_gray = make_tex(1, 1, gray);
    SDL_GPUTexture *t_2x2 = make_tex(2, 2, quadtex);
    SDL_GPUSamplerCreateInfo sc = {0};
    sc.min_filter = sc.mag_filter = SDL_GPU_FILTER_NEAREST; sc.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    sc.address_mode_u = sc.address_mode_v = sc.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    SDL_GPUSampler *s_clamp = SDL_CreateGPUSampler(dev, &sc);
    sc.address_mode_u = sc.address_mode_v = sc.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    SDL_GPUSampler *s_repeat = SDL_CreateGPUSampler(dev, &sc);
    sc.address_mode_u = sc.address_mode_v = sc.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_MIRRORED_REPEAT;
    SDL_GPUSampler *s_mirror = SDL_CreateGPUSampler(dev, &sc);

    Uint8 img[RT * RT * 4];

    /* readback available? (Cemu returns zeros) */
    {
        SDL_GPUTexture *t = make_rt();
        Draw d = {g_color, Q_FULL};
        draw_pass(t, 0, 0, 0, 1, &d, 1);   /* white quad over black */
        readback_ok = read_rt(t, img) && near_px(img, 32, 32, 255, 255, 255, 2);
        SDL_Log("supertux_probe: render target readback %s", readback_ok ? "works (results are self-checked)" : "does NOT work (Cemu?): results are unverified, look at the thumbnails");
        SDL_ReleaseGPUTexture(dev, t);
    }

    /* 0: gl_FragCoord. SDL_gpu says the origin is the top-left corner: g at the top row is small. */
    {
        SDL_GPUTexture *t = make_rt();
        Draw d = {g_frag, Q_FULL};
        draw_pass(t, 0, 0, 0, 1, &d, 1);
        read_rt(t, img);
        const bool top_left = near_px(img, 8, 8, 34, 34, 0, 6), bottom_left = near_px(img, 8, 8, 34, 221, 0, 6);
        SDL_Log("supertux_probe: gl_FragCoord origin: %s", top_left ? "top-left (as SDL_gpu specifies)" : bottom_left ? "bottom-left (GL style)" : "unexpected values");
        report(0, "gl_FragCoord (origin top-left)", t, top_left, img, 8, 8);
    }
    /* 1, 2: loop with a run-time trip count that samples a texture */
    for (int k = 0; k < 2; k++) {
        const float taps = k == 0 ? 6.0f : 11.0f, fu[4] = {taps, 0, 0, 0};
        SDL_GPUTexture *t = make_rt();
        Draw d = {g_loop, Q_FULL, t_gray, s_clamp, NULL, 0, fu, sizeof(fu)};
        draw_pass(t, 0, 0, 0, 1, &d, 1);
        read_rt(t, img);
        report(1 + k, k == 0 ? "loop, 6 iterations + texture" : "loop, 11 iterations + texture", t,
               near_px(img, 32, 32, 128, (int)(taps / 16.0f * 255.0f + 0.5f), 255, 5), img, 32, 32);
    }
    /* 3, 4: copy a render target to a texture, then sample it */
    {
        SDL_GPUTexture *a = make_rt(), *b = make_rt(), *c = make_rt();
        Draw da[2] = {{g_color, Q_LEFT_RED}, {g_color, Q_RIGHT_BLUE}};
        draw_pass(a, 0, 0, 0, 1, da, 2);
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
        SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
        SDL_GPUTextureLocation sl = {a, 0, 0, 0, 0, 0}, dl = {b, 0, 0, 0, 0, 0};
        SDL_CopyGPUTextureToTexture(cp, &sl, &dl, RT, RT, 1, false);
        SDL_EndGPUCopyPass(cp);
        SDL_SubmitGPUCommandBuffer(cb);
        SDL_WaitForGPUIdle(dev);
        read_rt(b, img);
        report(3, "copy render target -> texture", b, near_px(img, 8, 32, 255, 0, 0, 3) && near_px(img, 56, 32, 0, 0, 255, 3), img, 8, 32);
        Draw di = {g_inv, Q_FULL, b, s_clamp, NULL, 0, NULL, 0};
        draw_pass(c, 0, 0, 0, 1, &di, 1);
        read_rt(c, img);
        report(4, "sample the copy (invert)", c, near_px(img, 8, 32, 0, 255, 255, 3) && near_px(img, 56, 32, 255, 255, 0, 3), img, 8, 32);
    }
    /* 5, 6, 7: blend factors */
    {
        struct { const char *n; SDL_GPUGraphicsPipeline *g; int q; float cl[3]; int ex[3]; } bt[3] = {
            {"blend DST_COLOR / ZERO (mod)", g_mod, Q_MOD, {0.5f, 0.5f, 0.5f}, {128, 64, 0}},
            {"blend ONE / ONE (add)", g_add, Q_ADD, {0.25f, 0.25f, 0.25f}, {128, 128, 128}},
            {"blend SRC_ALPHA / 1-SRC_ALPHA", g_alpha, Q_ALPHA, {0, 0, 1}, {128, 0, 128}}};
        for (int k = 0; k < 3; k++) {
            SDL_GPUTexture *t = make_rt();
            Draw d = {bt[k].g, bt[k].q};
            draw_pass(t, bt[k].cl[0], bt[k].cl[1], bt[k].cl[2], 1, &d, 1);
            read_rt(t, img);
            report(5 + k, bt[k].n, t, near_px(img, 32, 32, bt[k].ex[0], bt[k].ex[1], bt[k].ex[2], 4), img, 32, 32);
        }
    }
    /* 8: mat3 uniform (scale 0.5): the white quad covers only the centre */
    {
        const float m[12] = {0.5f, 0, 0, 0,  0, 0.5f, 0, 0,  0, 0, 1, 0};   /* std140 mat3: three columns padded to vec4 */
        SDL_GPUTexture *t = make_rt();
        Draw d = {g_mat3, Q_FULL, NULL, NULL, m, sizeof(m), NULL, 0};
        draw_pass(t, 0, 0, 0, 1, &d, 1);
        read_rt(t, img);
        report(8, "mat3 uniform (vec3 * mat3)", t, near_px(img, 32, 32, 255, 255, 255, 3) && near_px(img, 20, 20, 255, 255, 255, 3) && near_px(img, 6, 6, 0, 0, 0, 3), img, 32, 32);
    }
    /* 9, 10, 11: address modes. 2x2 texture (red green / blue yellow), u runs 0..2 across the target, top row. */
    {
        SDL_GPUSampler *sm[3] = {s_repeat, s_mirror, s_clamp};
        const char *nm[3] = {"sampler REPEAT", "sampler MIRRORED_REPEAT", "sampler CLAMP_TO_EDGE"};
        /* expected colours at x = 8, 24, 40, 56 (u = .27, .77, 1.32, 1.77) */
        const int ex[3][4][3] = {
            {{255, 0, 0}, {0, 255, 0}, {255, 0, 0}, {0, 255, 0}},     /* repeat */
            {{255, 0, 0}, {0, 255, 0}, {0, 255, 0}, {255, 0, 0}},     /* mirror */
            {{255, 0, 0}, {0, 255, 0}, {0, 255, 0}, {0, 255, 0}}};    /* clamp */
        for (int k = 0; k < 3; k++) {
            SDL_GPUTexture *t = make_rt();
            Draw d = {g_tex, Q_UV2, t_2x2, sm[k], NULL, 0, NULL, 0};
            draw_pass(t, 0, 0, 0, 1, &d, 1);
            read_rt(t, img);
            bool ok = true;
            for (int i = 0; i < 4; i++) {
                ok = ok && near_px(img, 8 + 16 * i, 8, ex[k][i][0], ex[k][i][1], ex[k][i][2], 3);
            }
            report(9 + k, nm[k], t, ok, img, 40, 8);
        }
    }
    int np = 0, nf = 0, nu = 0;
    for (int i = 0; i < NTEST; i++) {
        np += res[i].status == PASS; nf += res[i].status == FAIL; nu += res[i].status == UNVERIFIED;
    }
    SDL_Log("supertux_probe: %d PASS, %d FAIL, %d unverified", np, nf, nu);

    /* thumbnails: 6 x 2 cells of 176 px with a coloured border */
    Pair p_sw_c = p_color, p_sw_t = p_tex;
    SDL_GPUGraphicsPipeline *sw_color = make_pipe(p_sw_c, swap_fmt, false, 0, 0), *sw_tex = make_pipe(p_sw_t, swap_fmt, false, 0, 0);
    Vtx dv[NTEST * 12];
    for (int i = 0; i < NTEST; i++) {
        const float cell = 176, gap = 32, x0 = 32 + (i % 6) * (cell + gap), y0 = 168 + (i / 6) * (cell + gap);
        const float cr = res[i].status == PASS ? 0.0f : res[i].status == FAIL ? 0.9f : 0.5f;
        const float cg = res[i].status == PASS ? 0.8f : res[i].status == FAIL ? 0.0f : 0.5f, cbb = res[i].status == UNVERIFIED ? 0.5f : 0.0f;
        #define NX(px) ((px) / 640.0f - 1.0f)
        #define NY(py) (1.0f - (py) / 360.0f)
        quad(dv + i * 12, NX(x0 - 8), NY(y0 + cell + 8), NX(x0 + cell + 8), NY(y0 - 8), 0, 0, 1, 1, cr, cg, cbb, 1);
        quad(dv + i * 12 + 6, NX(x0), NY(y0 + cell), NX(x0 + cell), NY(y0), 0, 0, 1, 1, 1, 1, 1, 1);
    }
    SDL_GPUBuffer *vb_disp = make_vb(dv, NTEST * 12);
    SDL_GPUSampler *s_lin = s_clamp;
    SDL_Log("supertux_probe: drawing the thumbnails (close with HOME)");
    for (int frame = 0; frame < 36000; frame++) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
        SDL_GPUTexture *sw = NULL;
        if (SDL_WaitAndAcquireGPUSwapchainTexture(cb, win, &sw, NULL, NULL) && sw) {
            SDL_GPUColorTargetInfo cti = {0};
            cti.texture = sw; cti.load_op = SDL_GPU_LOADOP_CLEAR; cti.store_op = SDL_GPU_STOREOP_STORE;
            cti.clear_color = (SDL_FColor){0.1f, 0.1f, 0.12f, 1};
            SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &cti, 1, NULL);
            SDL_GPUBufferBinding bb = {vb_disp, 0};
            SDL_BindGPUVertexBuffers(rp, 0, &bb, 1);
            for (int i = 0; i < NTEST; i++) {
                SDL_BindGPUGraphicsPipeline(rp, sw_color);
                SDL_DrawGPUPrimitives(rp, 6, 1, i * 12, 0);
                SDL_BindGPUGraphicsPipeline(rp, sw_tex);
                SDL_GPUTextureSamplerBinding sb = {res[i].rt, s_lin};
                SDL_BindGPUFragmentSamplers(rp, 0, &sb, 1);
                SDL_DrawGPUPrimitives(rp, 6, 1, i * 12 + 6, 0);
            }
            SDL_EndGPURenderPass(rp);
        }
        SDL_SubmitGPUCommandBuffer(cb);
        SDL_Event e;
        bool quit = false;
        while (SDL_PollEvent(&e)) {
            quit = quit || e.type == SDL_EVENT_QUIT;
        }
        if (quit) {
            break;
        }
    }
    SDL_WaitForGPUIdle(dev);
    SDL_DestroyGPUDevice(dev);
    SDL_Quit();
    return 0;
}
