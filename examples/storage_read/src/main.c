/* storage_read: self-checking tests of read-only storage buffers and storage textures in vertex and fragment shaders
 * (SDL_gpu on GX2). Each test draws into a 128x128 render target and checks pixels read back to the CPU.
 * Under Cemu a render target cannot be read back, so every panel is also shown on screen: a bar under the panel is green when
 * the check passed, red when it failed and yellow when it could not be checked (the picture is then the proof).
 *
 *   T1 vertex pull      vertex positions come from a storage buffer             -> red triangle on blue
 *   T2 fragment table   bar colours come from a storage buffer                  -> 8 coloured bars
 *   T3 storage texture  bar colours come from a storage texture (texelFetch)    -> the same 8 bars
 *   T4 table update     the buffer is uploaded again and drawn again            -> the 8 bars reversed
 *   T5 buffer readback  upload, download, compare                               -> bytes equal
 *   T6 mixed stage      a sampler (0) and a storage buffer (1) in one stage     -> tinted colour
 */
#include <SDL3/SDL.h>
#include <coreinit/debug.h>
#ifdef STORAGE_NET_HOST
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#endif
#include <stdio.h>
#include <string.h>

#include "pull_gsh.h"
#include "bars_gsh.h"
#if __has_include("fetch_gsh.h")
#include "fetch_gsh.h"
#define HAVE_FETCH 1
#endif
#if __has_include("mixed_gsh.h")
#include "mixed_gsh.h"
#define HAVE_MIXED 1
#endif

#define RT_W 128
#define RT_H 128
#define NTEST 6

/* ---------- log: OSReport (Cemu, debug output) and optionally UDP to a PC ---------- */
#ifdef STORAGE_NET_HOST
static int g_sock = -1;
static struct sockaddr_in g_dst;
#endif
static void SDLCALL log_out(void *ud, int cat, SDL_LogPriority pr, const char *msg)
{
    (void)ud; (void)cat; (void)pr;
    char buf[300];
    int j = 0;
    for (int i = 0; msg[i] && j < (int)sizeof(buf) - 6; i++) {
        buf[j++] = msg[i] == '%' ? 'p' : msg[i];
    }
    buf[j++] = '\n';
    buf[j] = 0;
    OSReport(buf);
#ifdef STORAGE_NET_HOST
    if (g_sock >= 0) {
        sendto(g_sock, buf, strlen(buf), 0, (struct sockaddr *)&g_dst, sizeof(g_dst));
    }
#endif
}

typedef struct Test
{
    const char *name;
    int state;                 /* 0 pass, 1 fail, 2 not checked */
    SDL_GPUTexture *rt;
} Test;

static Test g_t[NTEST];
static SDL_GPUDevice *g_dev;
static bool g_no_readback;     /* Cemu: a render target cannot be read back */
static int g_cur;

static void note(int state, const char *fmt, ...)
{
    char m[200];
    va_list ap;
    va_start(ap, fmt);
    SDL_vsnprintf(m, sizeof(m), fmt, ap);
    va_end(ap);
    if (state == 1) {
        g_t[g_cur].state = 1;
    } else if (state == 0 && g_t[g_cur].state != 1) {
        g_t[g_cur].state = 0;
    }
    SDL_Log("  %s: %s", state == 0 ? "ok" : state == 1 ? "FAIL" : "note", m);
}

static void wait_fence(SDL_GPUCommandBuffer *cb)
{
    SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
    if (f) {
        SDL_WaitForGPUFences(g_dev, true, &f, 1);
        SDL_ReleaseGPUFence(g_dev, f);
    }
}

static SDL_GPUShader *mk_shader(const unsigned char *code, size_t len, SDL_GPUShaderStage st, Uint32 nsamp, Uint32 nstex, Uint32 nsbuf)
{
    SDL_GPUShaderCreateInfo si;
    SDL_zero(si);
    si.code = code;
    si.code_size = len;
    si.entrypoint = "main";
    si.format = SDL_GPU_SHADERFORMAT_PRIVATE;
    si.stage = st;
    si.num_samplers = nsamp;
    si.num_storage_textures = nstex;
    si.num_storage_buffers = nsbuf;
    SDL_GPUShader *s = SDL_CreateGPUShader(g_dev, &si);
    if (!s) {
        note(1, "SDL_CreateGPUShader: %s", SDL_GetError());
    }
    return s;
}

static SDL_GPUGraphicsPipeline *mk_pipe(SDL_GPUShader *vs, SDL_GPUShader *fs)
{
    SDL_GPUColorTargetDescription cd;
    SDL_zero(cd);
    cd.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    SDL_GPUGraphicsPipelineCreateInfo pi;
    SDL_zero(pi);
    pi.vertex_shader = vs;
    pi.fragment_shader = fs;
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pi.target_info.color_target_descriptions = &cd;
    pi.target_info.num_color_targets = 1;
    SDL_GPUGraphicsPipeline *p = SDL_CreateGPUGraphicsPipeline(g_dev, &pi);
    if (!p) {
        note(1, "SDL_CreateGPUGraphicsPipeline: %s", SDL_GetError());
    }
    return p;
}

static SDL_GPUTexture *mk_rt(void)
{
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ti.width = RT_W;
    ti.height = RT_H;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture *t = SDL_CreateGPUTexture(g_dev, &ti);
    if (!t) {
        note(1, "SDL_CreateGPUTexture(RT): %s", SDL_GetError());
    }
    return t;
}

/* Uploads `data` to a new buffer with the given usage. */
static SDL_GPUBuffer *mk_buffer(SDL_GPUBufferUsageFlags usage, const void *data, Uint32 size)
{
    SDL_GPUBufferCreateInfo bi;
    SDL_zero(bi);
    bi.usage = usage;
    bi.size = size;
    SDL_GPUBuffer *b = SDL_CreateGPUBuffer(g_dev, &bi);
    if (!b) {
        note(1, "SDL_CreateGPUBuffer: %s", SDL_GetError());
        return NULL;
    }
    SDL_GPUTransferBufferCreateInfo ti;
    SDL_zero(ti);
    ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    ti.size = size;
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(g_dev, &ti);
    void *p = SDL_MapGPUTransferBuffer(g_dev, tb, false);
    SDL_memcpy(p, data, size);
    SDL_UnmapGPUTransferBuffer(g_dev, tb);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g_dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTransferBufferLocation src = {tb, 0};
    SDL_GPUBufferRegion dst = {b, 0, size};
    SDL_UploadToGPUBuffer(cp, &src, &dst, false);
    SDL_EndGPUCopyPass(cp);
    wait_fence(cb);
    SDL_ReleaseGPUTransferBuffer(g_dev, tb);
    return b;
}

static void upload_buffer(SDL_GPUBuffer *b, const void *data, Uint32 size)
{
    SDL_GPUTransferBufferCreateInfo ti;
    SDL_zero(ti);
    ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    ti.size = size;
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(g_dev, &ti);
    void *p = SDL_MapGPUTransferBuffer(g_dev, tb, false);
    SDL_memcpy(p, data, size);
    SDL_UnmapGPUTransferBuffer(g_dev, tb);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g_dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTransferBufferLocation src = {tb, 0};
    SDL_GPUBufferRegion dst = {b, 0, size};
    SDL_UploadToGPUBuffer(cp, &src, &dst, false);
    SDL_EndGPUCopyPass(cp);
    wait_fence(cb);
    SDL_ReleaseGPUTransferBuffer(g_dev, tb);
}

static SDL_GPUTexture *mk_tex(Uint32 w, Uint32 h, SDL_GPUTextureUsageFlags usage, const void *rgba)
{
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = usage;
    ti.width = w;
    ti.height = h;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture *t = SDL_CreateGPUTexture(g_dev, &ti);
    if (!t) {
        note(1, "SDL_CreateGPUTexture: %s", SDL_GetError());
        return NULL;
    }
    SDL_GPUTransferBufferCreateInfo tbi;
    SDL_zero(tbi);
    tbi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tbi.size = w * h * 4;
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(g_dev, &tbi);
    void *p = SDL_MapGPUTransferBuffer(g_dev, tb, false);
    SDL_memcpy(p, rgba, w * h * 4);
    SDL_UnmapGPUTransferBuffer(g_dev, tb);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g_dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTextureTransferInfo src = {tb, 0, 0, 0};
    SDL_GPUTextureRegion dst;
    SDL_zero(dst);
    dst.texture = t;
    dst.w = w;
    dst.h = h;
    dst.d = 1;
    SDL_UploadToGPUTexture(cp, &src, &dst, false);
    SDL_EndGPUCopyPass(cp);
    wait_fence(cb);
    SDL_ReleaseGPUTransferBuffer(g_dev, tb);
    return t;
}

/* RGBA8, malloc'd (SDL_free), or NULL when the emulator cannot read render targets back. */
static Uint8 *download_rt(SDL_GPUTexture *t)
{
    if (g_no_readback) {
        return NULL;
    }
    SDL_GPUTransferBufferCreateInfo tbi;
    SDL_zero(tbi);
    tbi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    tbi.size = RT_W * RT_H * 4;
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(g_dev, &tbi);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g_dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTextureRegion src;
    SDL_zero(src);
    src.texture = t;
    src.w = RT_W;
    src.h = RT_H;
    src.d = 1;
    SDL_GPUTextureTransferInfo dst = {tb, 0, RT_W, RT_H};
    SDL_DownloadFromGPUTexture(cp, &src, &dst);
    SDL_EndGPUCopyPass(cp);
    wait_fence(cb);
    Uint8 *out = (Uint8 *)SDL_malloc(RT_W * RT_H * 4);
    void *p = SDL_MapGPUTransferBuffer(g_dev, tb, false);
    if (out && p) {
        SDL_memcpy(out, p, RT_W * RT_H * 4);
    }
    SDL_UnmapGPUTransferBuffer(g_dev, tb);
    SDL_ReleaseGPUTransferBuffer(g_dev, tb);
    return out;
}

static void clear_rt(SDL_GPUTexture *rt, float r, float g, float b)
{
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g_dev);
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = rt;
    ct.clear_color = (SDL_FColor){r, g, b, 1};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
    SDL_EndGPURenderPass(rp);
    wait_fence(cb);
}

/* The emulator cannot read a render target back if a cleared one does not come back as cleared. */
static void calibrate_readback(void)
{
    SDL_GPUTexture *t = mk_rt();
    clear_rt(t, 0, 1, 0);
    Uint8 *img = download_rt(t);
    g_no_readback = !img || !(img[1] > 200 && img[0] < 50 && img[2] < 50);
    SDL_free(img);
    SDL_ReleaseGPUTexture(g_dev, t);
    SDL_Log("render target readback: %s", g_no_readback ? "NOT available (emulator): the panels are the proof" : "available");
}

static bool px_is(const Uint8 *img, int x, int y, int r, int g, int b, int tol)
{
    const Uint8 *p = img + ((size_t)y * RT_W + x) * 4;
    return SDL_abs(p[0] - r) <= tol && SDL_abs(p[1] - g) <= tol && SDL_abs(p[2] - b) <= tol;
}

/* Draws one pass into `rt` (cleared to blue) with the pipeline and the given binder, 3 vertices. */
typedef void (*BindFn)(SDL_GPURenderPass *rp, void *ud);

static void draw(SDL_GPUTexture *rt, SDL_GPUGraphicsPipeline *pipe, BindFn bind, void *ud)
{
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g_dev);
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = rt;
    ct.clear_color = (SDL_FColor){0, 0, 1, 1};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
    SDL_BindGPUGraphicsPipeline(rp, pipe);
    bind(rp, ud);
    SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    wait_fence(cb);
}

static const float k_table[8][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}, {0, 1, 1}, {1, 0, 1}, {1, 1, 1}, {0.5f, 0.5f, 0.5f}};

static void expected(int bar, bool reversed, int *r, int *g, int *b)
{
    const float *c = k_table[reversed ? 7 - bar : bar];
    *r = (int)(c[0] * 255.0f + 0.5f);
    *g = (int)(c[1] * 255.0f + 0.5f);
    *b = (int)(c[2] * 255.0f + 0.5f);
}

static void check_bars(SDL_GPUTexture *rt, bool reversed)
{
    Uint8 *img = download_rt(rt);
    if (!img) {
        note(2, "not checked (no render target readback)");
        return;
    }
    int bad = 0;
    for (int bar = 0; bar < 8; bar++) {
        int r, g, b;
        expected(bar, reversed, &r, &g, &b);
        if (!px_is(img, bar * 16 + 8, 64, r, g, b, 3)) {
            const Uint8 *p = img + ((size_t)64 * RT_W + bar * 16 + 8) * 4;
            note(1, "bar %d: got (%d,%d,%d), expected (%d,%d,%d)", bar, p[0], p[1], p[2], r, g, b);
            bad++;
        }
    }
    if (!bad) {
        note(0, "the 8 bars match");
    }
    SDL_free(img);
}

typedef struct Ctx
{
    SDL_GPUBuffer *buf;
    SDL_GPUTexture *tex;
    SDL_GPUSampler *samp;
} Ctx;

static void bind_vertex_buf(SDL_GPURenderPass *rp, void *ud)
{
    SDL_GPUBuffer *b = ((Ctx *)ud)->buf;
    SDL_BindGPUVertexStorageBuffers(rp, 0, &b, 1);
}

static void bind_fragment_buf(SDL_GPURenderPass *rp, void *ud)
{
    SDL_GPUBuffer *b = ((Ctx *)ud)->buf;
    SDL_BindGPUFragmentStorageBuffers(rp, 0, &b, 1);
}

static void bind_fragment_tex(SDL_GPURenderPass *rp, void *ud)
{
    SDL_GPUTexture *t = ((Ctx *)ud)->tex;
    SDL_BindGPUFragmentStorageTextures(rp, 0, &t, 1);
}

static void bind_mixed(SDL_GPURenderPass *rp, void *ud)
{
    Ctx *c = (Ctx *)ud;
    SDL_GPUTextureSamplerBinding sb = {c->tex, c->samp};
    SDL_BindGPUFragmentSamplers(rp, 0, &sb, 1);
    SDL_BindGPUFragmentStorageBuffers(rp, 0, &c->buf, 1);   /* storage slot 0 = GLSL binding 1 (after the sampler) */
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    SDL_SetLogOutputFunction(log_out, NULL);
#ifdef STORAGE_NET_HOST
    {
        unsigned a, b, c, d;
        if (SDL_sscanf(STORAGE_NET_HOST, "%u.%u.%u.%u", &a, &b, &c, &d) == 4) {
            g_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            memset(&g_dst, 0, sizeof(g_dst));
            g_dst.sin_family = AF_INET;
            g_dst.sin_port = htons(4405);
            g_dst.sin_addr.s_addr = htonl((a << 24) | (b << 16) | (c << 8) | d);
        }
    }
#endif
    SDL_Init(SDL_INIT_VIDEO);
    SDL_SetHint("SDL_GPU_GX2_UBO_INVALIDATE", "perpush");
    SDL_SetHint(SDL_HINT_GPU_DRIVER, "gx2");
    SDL_Window *win = SDL_CreateWindow("storage_read", 1280, 720, 0);
    g_dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_PRIVATE, false, "gx2");
    if (!win || !g_dev || !SDL_ClaimWindowForGPUDevice(g_dev, win)) {
        SDL_Log("ERROR: %s", SDL_GetError());
        return 2;
    }
    SDL_SetGPUSwapchainParameters(g_dev, win, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_VSYNC);
    SDL_Log("storage_read: start");
    calibrate_readback();

    for (int i = 0; i < NTEST; i++) {
        g_t[i].state = 2;
        g_t[i].rt = mk_rt();
    }
    static const char *names[NTEST] = {"T1 vertex pull", "T2 fragment table", "T3 storage texture", "T4 table update", "T5 buffer readback", "T6 sampler + buffer"};
    for (int i = 0; i < NTEST; i++) {
        g_t[i].name = names[i];
    }

    SDL_GPUShader *vs_pull = mk_shader(pull_gsh, pull_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 0, 1);
    SDL_GPUShader *fs_pull = mk_shader(pull_gsh, pull_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0, 0);
    SDL_GPUShader *vs_bars = mk_shader(bars_gsh, bars_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 0, 0);
    SDL_GPUShader *fs_bars = mk_shader(bars_gsh, bars_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0, 1);
#ifdef HAVE_FETCH
    SDL_GPUShader *vs_fetch = mk_shader(fetch_gsh, fetch_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 0, 0);
    SDL_GPUShader *fs_fetch = mk_shader(fetch_gsh, fetch_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1, 0);
#else
    SDL_GPUShader *vs_fetch = NULL, *fs_fetch = NULL;
#endif
#ifdef HAVE_MIXED
    SDL_GPUShader *vs_mixed = mk_shader(mixed_gsh, mixed_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 0, 0);
    SDL_GPUShader *fs_mixed = mk_shader(mixed_gsh, mixed_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 0, 1);
#else
    SDL_GPUShader *vs_mixed = NULL, *fs_mixed = NULL;
#endif

    /* T1 */
    g_cur = 0;
    SDL_Log("== %s", g_t[0].name);
    {
        static const float tri[6] = {-1, -1, 1, -1, 0, 1};
        Ctx c = {mk_buffer(SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, tri, sizeof(tri)), NULL, NULL};
        SDL_GPUGraphicsPipeline *p = vs_pull && fs_pull ? mk_pipe(vs_pull, fs_pull) : NULL;
        if (c.buf && p) {
            draw(g_t[0].rt, p, bind_vertex_buf, &c);
            Uint8 *img = download_rt(g_t[0].rt);
            if (!img) {
                note(2, "not checked (no render target readback)");
            } else {
                bool centre = px_is(img, 64, 64, 255, 0, 0, 3);
                bool top = px_is(img, 3, 3, 0, 0, 255, 3), bottom = px_is(img, 3, 124, 0, 0, 255, 3);
                if (centre && (top != bottom)) {
                    note(0, "triangle drawn from the vertex storage buffer");
                } else {
                    note(1, "centre red=%d, corner blue top=%d bottom=%d", centre, top, bottom);
                }
                SDL_free(img);
            }
        }
        if (p) SDL_ReleaseGPUGraphicsPipeline(g_dev, p);
        if (c.buf) SDL_ReleaseGPUBuffer(g_dev, c.buf);
    }

    /* T2, T4 */
    SDL_GPUGraphicsPipeline *p_bars = vs_bars && fs_bars ? mk_pipe(vs_bars, fs_bars) : NULL;
    g_cur = 1;
    SDL_Log("== %s", g_t[1].name);
    Ctx cb2 = {mk_buffer(SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, k_table, sizeof(k_table)), NULL, NULL};
    if (cb2.buf && p_bars) {
        draw(g_t[1].rt, p_bars, bind_fragment_buf, &cb2);
        check_bars(g_t[1].rt, false);
    }
    g_cur = 3;
    SDL_Log("== %s", g_t[3].name);
    if (cb2.buf && p_bars) {
        float rev[8][3];
        for (int i = 0; i < 8; i++) {
            memcpy(rev[i], k_table[7 - i], sizeof(rev[i]));
        }
        upload_buffer(cb2.buf, rev, sizeof(rev));
        draw(g_t[3].rt, p_bars, bind_fragment_buf, &cb2);
        check_bars(g_t[3].rt, true);
    }

    /* T3 */
    g_cur = 2;
    SDL_Log("== %s", g_t[2].name);
    {
        Uint8 texels[8][4];
        for (int i = 0; i < 8; i++) {
            int r, g, b;
            expected(i, false, &r, &g, &b);
            texels[i][0] = (Uint8)r; texels[i][1] = (Uint8)g; texels[i][2] = (Uint8)b; texels[i][3] = 255;
        }
        Ctx c = {NULL, mk_tex(8, 1, SDL_GPU_TEXTUREUSAGE_GRAPHICS_STORAGE_READ, texels), NULL};
        SDL_GPUGraphicsPipeline *p = vs_fetch && fs_fetch ? mk_pipe(vs_fetch, fs_fetch) : NULL;
        if (c.tex && p) {
            draw(g_t[2].rt, p, bind_fragment_tex, &c);
            check_bars(g_t[2].rt, false);
        }
        if (p) SDL_ReleaseGPUGraphicsPipeline(g_dev, p);
        if (c.tex) SDL_ReleaseGPUTexture(g_dev, c.tex);
    }

    /* T5 */
    g_cur = 4;
    SDL_Log("== %s", g_t[4].name);
    {
        Uint32 pat[256];
        for (Uint32 i = 0; i < 256; i++) {
            pat[i] = 0x9E3779B1u * (i + 1);
        }
        SDL_GPUBuffer *b = mk_buffer(SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, pat, sizeof(pat));
        if (b) {
            SDL_GPUTransferBufferCreateInfo ti;
            SDL_zero(ti);
            ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
            ti.size = sizeof(pat);
            SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(g_dev, &ti);
            SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g_dev);
            SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
            SDL_GPUBufferRegion src = {b, 0, sizeof(pat)};
            SDL_GPUTransferBufferLocation dst = {tb, 0};
            SDL_DownloadFromGPUBuffer(cp, &src, &dst);
            SDL_EndGPUCopyPass(cp);
            wait_fence(cb);
            const void *p = SDL_MapGPUTransferBuffer(g_dev, tb, false);
            if (p && memcmp(p, pat, sizeof(pat)) == 0) {
                note(0, "1024 bytes read back equal");
            } else {
                note(1, "the downloaded bytes differ");
            }
            SDL_UnmapGPUTransferBuffer(g_dev, tb);
            SDL_ReleaseGPUTransferBuffer(g_dev, tb);
            SDL_ReleaseGPUBuffer(g_dev, b);
        }
        clear_rt(g_t[4].rt, 0.2f, 0.2f, 0.2f);
    }

    /* T6 */
    g_cur = 5;
    SDL_Log("== %s", g_t[5].name);
    {
        static const Uint8 white_ish[4] = {255, 128, 64, 255};
        static const float tint[3] = {1.0f, 0.5f, 1.0f};
        SDL_GPUSamplerCreateInfo si;
        SDL_zero(si);
        si.min_filter = si.mag_filter = SDL_GPU_FILTER_NEAREST;
        si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        Ctx c = {mk_buffer(SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, tint, sizeof(tint)), mk_tex(1, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER, white_ish),
                 SDL_CreateGPUSampler(g_dev, &si)};
        SDL_GPUGraphicsPipeline *p = vs_mixed && fs_mixed ? mk_pipe(vs_mixed, fs_mixed) : NULL;
        if (c.buf && c.tex && p) {
            draw(g_t[5].rt, p, bind_mixed, &c);
            Uint8 *img = download_rt(g_t[5].rt);
            if (!img) {
                note(2, "not checked (no render target readback)");
            } else {
                if (px_is(img, 64, 64, 255, 64, 64, 3)) {
                    note(0, "sampler and storage buffer resolve to different units");
                } else {
                    const Uint8 *q = img + ((size_t)64 * RT_W + 64) * 4;
                    note(1, "got (%d,%d,%d), expected (255,64,64)", q[0], q[1], q[2]);
                }
                SDL_free(img);
            }
        }
        if (p) SDL_ReleaseGPUGraphicsPipeline(g_dev, p);
        if (c.buf) SDL_ReleaseGPUBuffer(g_dev, c.buf);
        if (c.tex) SDL_ReleaseGPUTexture(g_dev, c.tex);
        if (c.samp) SDL_ReleaseGPUSampler(g_dev, c.samp);
    }

    SDL_Log("---- results ----");
    int npass = 0, nfail = 0, nskip = 0;
    for (int i = 0; i < NTEST; i++) {
        SDL_Log("%s: %s", g_t[i].name, g_t[i].state == 0 ? "PASS" : g_t[i].state == 1 ? "FAIL" : "NOT CHECKED");
        npass += g_t[i].state == 0;
        nfail += g_t[i].state == 1;
        nskip += g_t[i].state == 2;
    }
    SDL_Log("storage_read: %d pass, %d fail, %d not checked", npass, nfail, nskip);

    /* Panels on screen: 6 panels of 128x128 drawn at 2x, with a status bar under each. */
    SDL_GPUTexture *bar[3];
    static const float colours[3][3] = {{0, 0.8f, 0}, {0.9f, 0, 0}, {0.9f, 0.8f, 0}};
    for (int i = 0; i < 3; i++) {
        bar[i] = mk_rt();
        clear_rt(bar[i], colours[i][0], colours[i][1], colours[i][2]);
    }
    Uint32 frames = 0;
    bool quit = false;
    while (!quit) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) {
                quit = true;
            }
        }
        SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(g_dev);
        SDL_GPUTexture *sw = NULL;
        Uint32 sw_w = 0, sw_h = 0;
        if (SDL_WaitAndAcquireGPUSwapchainTexture(cmd, win, &sw, &sw_w, &sw_h) && sw) {
            SDL_GPUColorTargetInfo ct;
            SDL_zero(ct);
            ct.texture = sw;
            ct.clear_color = (SDL_FColor){0.1f, 0.1f, 0.1f, 1};
            ct.load_op = SDL_GPU_LOADOP_CLEAR;
            ct.store_op = SDL_GPU_STOREOP_STORE;
            SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cmd, &ct, 1, NULL);
            SDL_EndGPURenderPass(rp);
            for (int i = 0; i < NTEST; i++) {
                SDL_GPUBlitInfo bi;
                SDL_zero(bi);
                bi.source.texture = g_t[i].rt;
                bi.source.w = RT_W;
                bi.source.h = RT_H;
                bi.destination.texture = sw;
                bi.destination.x = 40 + 200 * i;
                bi.destination.y = 200;
                bi.destination.w = 180;
                bi.destination.h = 180;
                bi.load_op = SDL_GPU_LOADOP_DONT_CARE;
                bi.filter = SDL_GPU_FILTER_NEAREST;
                SDL_BlitGPUTexture(cmd, &bi);
                bi.source.texture = bar[g_t[i].state];
                bi.destination.y = 400;
                bi.destination.h = 30;
                SDL_BlitGPUTexture(cmd, &bi);
            }
            SDL_SubmitGPUCommandBuffer(cmd);
        } else {
            SDL_CancelGPUCommandBuffer(cmd);
        }
        frames++;
        if (frames == 60) {
            SDL_Log("storage_read: showing the results");
        }
    }
    SDL_WaitForGPUIdle(g_dev);
    SDL_ReleaseWindowFromGPUDevice(g_dev, win);
    SDL_DestroyGPUDevice(g_dev);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return nfail ? 1 : 0;
}
