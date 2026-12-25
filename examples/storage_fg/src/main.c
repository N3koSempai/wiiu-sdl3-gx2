/* storage_fg: diagnostic for the GX2 SDL_gpu driver. A bar table is read from a read-only storage buffer in the
 * fragment shader; the result is read back and checked.
 *
 *   C1  clear at the start of the pass, then draw
 *   C2  HOME menu between two render passes
 *   C3a HOME menu INSIDE a render pass, render target in MEM2 (only the GPU state is at stake)
 *   C3b the same with the render target where the driver puts it by default (MEM1 is lost with the foreground)
 *
 *   C4  HOME inside a render pass that draws to the screen (swapchain): checked by eye, take a photo
 *
 * With the driver's own context state: C3a 8/8, C3b 0/8 (what was drawn before HOME lived in MEM1), C4 only the
 * lower block of bars.
 *
 *   C5  like C3a with a VERTEX storage buffer (vertex pulling): 2/2
 *   C6  a declared storage slot left unbound reads zeros (black bars), not the buffer of an earlier pass: runs by itself
 *
 * C3, C4 and C5 open the HOME menu inside a render pass: a driver that does not handle it can hang the GPU. Every step is appended to sd:/storage_fg.txt before it runs.
 * Keys: A/B/X/Y continue, + runs a dangerous case, - skips it.
 */
#include <SDL3/SDL.h>
#include <coreinit/debug.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "bars_gsh.h"
#include "pull_gsh.h"

#define RT_W 128
#define RT_H 128
#define NCASE 4

static SDL_GPUDevice *g_dev;
static SDL_Window *g_win;
static bool g_no_readback;
static bool g_quit;
static int g_returns;          /* times the application came back to the foreground */

static void say(const char *fmt, ...)
{
    char m[240];
    va_list ap;
    va_start(ap, fmt);
    SDL_vsnprintf(m, sizeof(m) - 1, fmt, ap);
    va_end(ap);
    OSReport("storage_fg: %s\n", m);
    FILE *f = fopen("fs:/vol/external01/storage_fg.txt", "a");
    if (f) {
        fprintf(f, "%s\n", m);
        fclose(f);
    }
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
        say("SDL_CreateGPUShader: %s", SDL_GetError());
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
        say("SDL_CreateGPUGraphicsPipeline: %s", SDL_GetError());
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
        say("SDL_CreateGPUTexture(RT): %s", SDL_GetError());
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
        say("SDL_CreateGPUBuffer: %s", SDL_GetError());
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

static SDL_GPUTexture *mk_tex_empty(Uint32 w, Uint32 h)
{
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ti.width = w;
    ti.height = h;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
    return SDL_CreateGPUTexture(g_dev, &ti);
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
    say("render target readback: %s", g_no_readback ? "NOT available (emulator): the panels are the proof" : "available");
}

static bool px_is(const Uint8 *img, int x, int y, int r, int g, int b, int tol)
{
    const Uint8 *p = img + ((size_t)y * RT_W + x) * 4;
    return SDL_abs(p[0] - r) <= tol && SDL_abs(p[1] - g) <= tol && SDL_abs(p[2] - b) <= tol;
}


static const float k_table[8][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}, {0, 1, 1}, {1, 0, 1}, {1, 1, 1}, {0.5f, 0.5f, 0.5f}};

static SDL_GPUGraphicsPipeline *g_pipe;
static SDL_GPUBuffer *g_table;
static SDL_GPUTexture *g_screen;       /* text layer, 320x180 */
static SDL_Surface *g_text;
static SDL_Renderer *g_soft;
static char g_result[NCASE][40];
static char g_c4[40] = "C4 screen pass          -";
static char g_c5[40] = "C5 vertex buf HOME      -";
static char g_c6[40] = "C6 unbound slot         -";
static SDL_GPUTexture *g_panel[NCASE];
static const char *k_case[NCASE] = {"C1 clear+draw", "C2 HOME between passes", "C3a HOME in pass MEM2", "C3b HOME in pass MEM1"};

static bool SDLCALL watch(void *ud, SDL_Event *e)
{
    (void)ud;
    if (e->type == SDL_EVENT_DID_ENTER_FOREGROUND) {
        g_returns++;
    } else if (e->type == SDL_EVENT_QUIT) {
        g_quit = true;
    }
    return true;
}

/* Draws the text screen (results, panels and up to three lines of instructions) and presents it. */
static void show(const char *l1, const char *l2, const char *l3)
{
    if (g_quit) {
        return;   /* HOME menu closing the app: ProcUI is already shut down */
    }
    SDL_SetRenderDrawColor(g_soft, 20, 20, 20, 255);
    SDL_RenderClear(g_soft);
    SDL_SetRenderDrawColor(g_soft, 255, 255, 255, 255);
    SDL_RenderDebugText(g_soft, 8, 8, "storage_fg");
    for (int i = 0; i < NCASE; i++) {
        SDL_RenderDebugTextFormat(g_soft, 8, 24.0f + 12.0f * i, "%-23s %s", k_case[i], g_result[i]);
    }
    SDL_RenderDebugText(g_soft, 8, 24.0f + 12.0f * NCASE, g_c4);
    SDL_RenderDebugText(g_soft, 8, 36.0f + 12.0f * NCASE, g_c5);
    SDL_RenderDebugText(g_soft, 8, 48.0f + 12.0f * NCASE, g_c6);
    SDL_RenderDebugText(g_soft, 8, 144, l1);
    SDL_RenderDebugText(g_soft, 8, 156, l2);
    SDL_RenderDebugText(g_soft, 8, 168, l3);
    SDL_RenderPresent(g_soft);

    SDL_GPUTransferBufferCreateInfo tbi;
    SDL_zero(tbi);
    tbi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tbi.size = 320 * 180 * 4;
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(g_dev, &tbi);
    Uint8 *p = (Uint8 *)SDL_MapGPUTransferBuffer(g_dev, tb, false);
    for (int y = 0; y < 180; y++) {
        SDL_memcpy(p + y * 320 * 4, (const Uint8 *)g_text->pixels + y * g_text->pitch, 320 * 4);
    }
    SDL_UnmapGPUTransferBuffer(g_dev, tb);

    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g_dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTextureTransferInfo src = {tb, 0, 0, 0};
    SDL_GPUTextureRegion dst;
    SDL_zero(dst);
    dst.texture = g_screen;
    dst.w = 320;
    dst.h = 180;
    dst.d = 1;
    SDL_UploadToGPUTexture(cp, &src, &dst, false);
    SDL_EndGPUCopyPass(cp);
    SDL_GPUTexture *sw = NULL;
    Uint32 w = 0, h = 0;
    if (SDL_WaitAndAcquireGPUSwapchainTexture(cb, g_win, &sw, &w, &h) && sw) {
        SDL_GPUBlitInfo bi;
        SDL_zero(bi);
        bi.source.texture = g_screen;
        bi.source.w = 320;
        bi.source.h = 180;
        bi.destination.texture = sw;
        bi.destination.w = w;
        bi.destination.h = h;
        bi.load_op = SDL_GPU_LOADOP_DONT_CARE;
        bi.filter = SDL_GPU_FILTER_NEAREST;
        SDL_BlitGPUTexture(cb, &bi);
        for (int i = 0; i < NCASE; i++) {
            if (!g_panel[i]) {
                continue;
            }
            bi.source.texture = g_panel[i];
            bi.source.w = RT_W;
            bi.source.h = RT_H;
            bi.destination.x = w * (40 + 220 * i) / 1280;
            bi.destination.y = h * 430 / 720;
            bi.destination.w = w * 130 / 1280;
            bi.destination.h = h * 130 / 720;
            bi.load_op = SDL_GPU_LOADOP_LOAD;
            SDL_BlitGPUTexture(cb, &bi);
        }
    }
    wait_fence(cb);
    SDL_ReleaseGPUTransferBuffer(g_dev, tb);
}

typedef enum { KEY_ANY, KEY_RUN, KEY_SKIP, KEY_QUIT } Key;

/* Keeps the screen up until a key arrives. With `confirm`, only + and - count. */
static Key wait_key(const char *l1, const char *l2, const char *l3, bool confirm)
{
    SDL_FlushEvent(SDL_EVENT_GAMEPAD_BUTTON_DOWN);
    while (!g_quit) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
                SDL_OpenGamepad(e.gdevice.which);
            } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                const int b = e.gbutton.button;
                if (confirm && b == SDL_GAMEPAD_BUTTON_START) {
                    return KEY_RUN;
                }
                if (confirm && b == SDL_GAMEPAD_BUTTON_BACK) {
                    return KEY_SKIP;
                }
                if (!confirm && b <= SDL_GAMEPAD_BUTTON_NORTH) {
                    return KEY_ANY;
                }
            }
        }
        show(l1, l2, l3);
    }
    return KEY_QUIT;
}

static void begin(SDL_GPUCommandBuffer **cb, SDL_GPURenderPass **rp, SDL_GPUTexture *rt)
{
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = rt;
    ct.clear_color = (SDL_FColor){0.25f, 0.25f, 0.25f, 1};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    *cb = SDL_AcquireGPUCommandBuffer(g_dev);
    *rp = SDL_BeginGPURenderPass(*cb, &ct, 1, NULL);
    SDL_BindGPUGraphicsPipeline(*rp, g_pipe);
    SDL_BindGPUFragmentStorageBuffers(*rp, 0, &g_table, 1);
}

/* Draws the bars in one half (0 top, 1 bottom) without binding anything again. */
static void draw_half(SDL_GPURenderPass *rp, int half)
{
    const SDL_Rect r = {0, half * RT_H / 2, RT_W, RT_H / 2};
    SDL_SetGPUScissor(rp, &r);
    SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0);
}

/* Returns the number of bars that match in the row `y`. */
static int bars_ok(const Uint8 *img, int y)
{
    int ok = 0;
    for (int bar = 0; bar < 8; bar++) {
        const float *c = k_table[bar];
        ok += px_is(img, bar * 16 + 8, y, (int)(c[0] * 255 + 0.5f), (int)(c[1] * 255 + 0.5f), (int)(c[2] * 255 + 0.5f), 3);
    }
    return ok;
}

static void verdict(int i, SDL_GPUTexture *rt, int want_top)
{
    Uint8 *img = download_rt(rt);
    g_panel[i] = rt;
    if (!img) {
        SDL_strlcpy(g_result[i], "NOT CHECKED", sizeof(g_result[i]));
    } else {
        const int top = bars_ok(img, RT_H / 4), bottom = bars_ok(img, 3 * RT_H / 4);
        SDL_snprintf(g_result[i], sizeof(g_result[i]), "%s %d/%d", top == want_top && bottom == 8 ? "PASS" : "FAIL", top, bottom);
        SDL_free(img);
    }
    say("%s: %s (bars ok top/bottom)", k_case[i], g_result[i]);
}

static SDL_GPUTexture *mk_rt_in(const char *memory)
{
    SDL_SetHint("SDL_GPU_GX2_RT_MEMORY", memory);
    SDL_GPUTexture *t = mk_rt();
    SDL_SetHint("SDL_GPU_GX2_RT_MEMORY", "auto");
    return t;
}

static void draw_whole(int i)
{
    SDL_GPUTexture *rt = mk_rt();
    SDL_GPUCommandBuffer *cb;
    SDL_GPURenderPass *rp;
    say("%s: drawing", k_case[i]);
    begin(&cb, &rp, rt);
    draw_half(rp, 0);
    draw_half(rp, 1);
    SDL_EndGPURenderPass(rp);
    wait_fence(cb);
    verdict(i, rt, 8);
}

/* Opens a pass, draws the top half, waits for a HOME round trip while the pass is open, draws the bottom half. */
static void case_in_pass(int i, const char *memory)
{
    SDL_GPUTexture *rt = mk_rt_in(memory);
    SDL_GPUCommandBuffer *cb;
    SDL_GPURenderPass *rp;
    SDL_strlcpy(g_result[i], "waiting for HOME", sizeof(g_result[i]));
    for (int f = 0; f < 3; f++) {
        show("NOW: press HOME, then close the", "HOME menu (do NOT close the app).", "Times out in 30 s.");
    }
    say("%s: pass open, waiting for HOME", k_case[i]);
    begin(&cb, &rp, rt);
    draw_half(rp, 0);
    const int before = g_returns;
    const Uint64 limit = SDL_GetTicks() + 30000;
    while (g_returns == before && !g_quit && SDL_GetTicks() < limit) {
        SDL_PumpEvents();
        SDL_Delay(16);
    }
    const bool went = g_returns != before;
    say("%s: %s, drawing the bottom half", k_case[i], went ? "back in the foreground" : "no HOME round trip");
    draw_half(rp, 1);
    SDL_EndGPURenderPass(rp);
    say("%s: submitting", k_case[i]);
    wait_fence(cb);
    say("%s: GPU finished", k_case[i]);
    if (went) {
        verdict(i, rt, i == 3 ? 0 : 8);   /* C3b: the top half went away with MEM1 */
    } else {
        SDL_strlcpy(g_result[i], "NOT RUN (no HOME)", sizeof(g_result[i]));
    }
}

/* C4: the pass targets the swapchain. Two blocks of bars at the top left: one before HOME, one after. */
static void case_swapchain(void)
{
    for (int f = 0; f < 3; f++) {
        show("NOW: press HOME, then close the", "HOME menu (do NOT close the app).", "Times out in 30 s.");
    }
    say("C4: pass on the screen open, waiting for HOME");
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g_dev);
    SDL_GPUTexture *sw = NULL;
    Uint32 w = 0, h = 0;
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(cb, g_win, &sw, &w, &h) || !sw) {
        SDL_CancelGPUCommandBuffer(cb);
        say("C4: no swapchain texture");
        return;
    }
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = sw;
    ct.clear_color = (SDL_FColor){0.25f, 0.25f, 0.25f, 1};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
    SDL_BindGPUGraphicsPipeline(rp, g_pipe);
    SDL_BindGPUFragmentStorageBuffers(rp, 0, &g_table, 1);
    SDL_Rect r = {0, 0, 128, 128};
    SDL_SetGPUScissor(rp, &r);
    SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0);
    const int before = g_returns;
    const Uint64 limit = SDL_GetTicks() + 30000;
    while (g_returns == before && !g_quit && SDL_GetTicks() < limit) {
        SDL_PumpEvents();
        SDL_Delay(16);
    }
    say("C4: %s, drawing the lower block", g_returns != before ? "back in the foreground" : "no HOME round trip");
    r.y = 160;
    SDL_SetGPUScissor(rp, &r);
    SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    say("C4: submitting");
    wait_fence(cb);
    say("C4: GPU finished, the frame is on screen (take a photo)");
    /* keep that frame on screen: nothing else is presented until a key */
    SDL_FlushEvent(SDL_EVENT_GAMEPAD_BUTTON_DOWN);
    bool key = false;
    while (!key && !g_quit) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            key |= e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button <= SDL_GAMEPAD_BUTTON_NORTH;
        }
        SDL_Delay(16);
    }
    SDL_strlcpy(g_c4, "C4 screen pass: see photo", sizeof(g_c4));
}

/* C5: positions of a full-screen triangle pulled from a vertex storage buffer; HOME between the two halves. */
static void case_vertex(void)
{
    static const float tri[6] = {-1, -1, 3, -1, -1, 3};
    SDL_GPUBuffer *pos = mk_buffer(SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, tri, sizeof(tri));
    SDL_GPUShader *vs = mk_shader(pull_gsh, pull_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 0, 1);
    SDL_GPUShader *fs = mk_shader(pull_gsh, pull_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0, 0);
    SDL_GPUGraphicsPipeline *p = mk_pipe(vs, fs);
    SDL_GPUTexture *rt = mk_rt_in("mem2");
    for (int f = 0; f < 3; f++) {
        show("NOW: press HOME, then close the", "HOME menu (do NOT close the app).", "Times out in 30 s.");
    }
    say("C5: pass open, waiting for HOME");
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = rt;
    ct.clear_color = (SDL_FColor){0.25f, 0.25f, 0.25f, 1};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g_dev);
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_BindGPUVertexStorageBuffers(rp, 0, &pos, 1);
    draw_half(rp, 0);
    const int before = g_returns;
    const Uint64 limit = SDL_GetTicks() + 30000;
    while (g_returns == before && !g_quit && SDL_GetTicks() < limit) {
        SDL_PumpEvents();
        SDL_Delay(16);
    }
    const bool went = g_returns != before;
    say("C5: %s, drawing the bottom half", went ? "back in the foreground" : "no HOME round trip");
    draw_half(rp, 1);
    SDL_EndGPURenderPass(rp);
    say("C5: submitting");
    wait_fence(cb);
    say("C5: GPU finished");
    Uint8 *img = download_rt(rt);
    if (!went) {
        SDL_strlcpy(g_c5, "C5 vertex buf HOME      NOT RUN", sizeof(g_c5));
    } else if (!img) {
        SDL_strlcpy(g_c5, "C5 vertex buf HOME      NOT CHECKED", sizeof(g_c5));
    } else {
        const int ok = (int)px_is(img, 64, RT_H / 4, 255, 0, 0, 3) + (int)px_is(img, 64, 3 * RT_H / 4, 255, 0, 0, 3);
        SDL_snprintf(g_c5, sizeof(g_c5), "C5 vertex buf HOME      %s %d/2", ok == 2 ? "PASS" : "FAIL", ok);
    }
    SDL_free(img);
    say("%s", g_c5);
}

/* C6: C1 left a table bound in the hardware; a new pass that binds none must read zeros. */
static void case_unbound(void)
{
    SDL_GPUTexture *rt = mk_rt();
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = rt;
    ct.clear_color = (SDL_FColor){0.25f, 0.25f, 0.25f, 1};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    say("C6: drawing with the storage slot unbound");
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g_dev);
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
    SDL_BindGPUGraphicsPipeline(rp, g_pipe);
    SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    wait_fence(cb);
    Uint8 *img = download_rt(rt);
    if (!img) {
        SDL_strlcpy(g_c6, "C6 unbound slot         NOT CHECKED", sizeof(g_c6));
    } else {
        int black = 0;
        for (int bar = 0; bar < 8; bar++) {
            black += px_is(img, bar * 16 + 8, RT_H / 2, 0, 0, 0, 3);
        }
        SDL_snprintf(g_c6, sizeof(g_c6), "C6 unbound slot         %s %d/8", black == 8 ? "PASS" : "FAIL", black);
        SDL_free(img);
    }
    say("%s", g_c6);
    SDL_ReleaseGPUTexture(g_dev, rt);
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD);
    SDL_SetHint(SDL_HINT_GPU_DRIVER, "gx2");
    g_win = SDL_CreateWindow("storage_fg", 1280, 720, 0);
    g_dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_PRIVATE, false, "gx2");
    say("---- start ----");
    if (!g_win || !g_dev || !SDL_ClaimWindowForGPUDevice(g_dev, g_win)) {
        say("ERROR: %s", SDL_GetError());
        return 2;
    }
    SDL_AddEventWatch(watch, NULL);
    calibrate_readback();
    g_text = SDL_CreateSurface(320, 180, SDL_PIXELFORMAT_RGBA32);
    g_soft = SDL_CreateSoftwareRenderer(g_text);
    g_screen = mk_tex_empty(320, 180);
    SDL_GPUShader *vs = mk_shader(bars_gsh, bars_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 0, 0);
    SDL_GPUShader *fs = mk_shader(bars_gsh, bars_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0, 1);
    g_pipe = mk_pipe(vs, fs);
    g_table = mk_buffer(SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, k_table, sizeof(k_table));
    for (int i = 0; i < NCASE; i++) {
        SDL_strlcpy(g_result[i], "-", sizeof(g_result[i]));
    }

    draw_whole(0);
    case_unbound();
    if (wait_key("C1 done.", "Press A to go on to C2.", "", false) == KEY_QUIT) {
        goto done;
    }

    {
        const int before = g_returns;
        say("C2: waiting for HOME between passes");
        while (g_returns == before && !g_quit) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
            }
            show("C2: press HOME, then close the", "HOME menu (do NOT close the app).", "");
        }
        if (g_quit) {
            goto done;
        }
        draw_whole(1);
    }

    for (int i = 2; i < NCASE && !g_quit; i++) {
        const Key k = wait_key(i == 2 ? "C3a CAN HANG THE CONSOLE (then hold" : "C3b CAN HANG THE CONSOLE (then hold",
                               "POWER to turn it off).", "+ run it     - skip it", true);
        if (k == KEY_QUIT) {
            break;
        }
        if (k == KEY_SKIP) {
            SDL_strlcpy(g_result[i], "SKIPPED", sizeof(g_result[i]));
            say("%s: skipped", k_case[i]);
            continue;
        }
        case_in_pass(i, i == 2 ? "mem2" : "auto");
    }

    if (!g_quit && wait_key("C4 CAN HANG THE CONSOLE. After HOME,", "PHOTO the screen, then press A.",
                            "+ run it     - skip it", true) == KEY_RUN) {
        case_swapchain();
    }

    if (!g_quit && wait_key("C5 CAN HANG THE CONSOLE (then hold", "POWER to turn it off).",
                            "+ run it     - skip it", true) == KEY_RUN) {
        case_vertex();
    }

    while (!g_quit) {
        wait_key("Finished. Take a photo.", "Exit with HOME -> close.", "", false);
    }
done:
    say("exit: quit received");
    SDL_WaitForGPUIdle(g_dev);
    say("exit: GPU idle");
    SDL_ReleaseWindowFromGPUDevice(g_dev, g_win);
    say("exit: window released");
    SDL_DestroyGPUDevice(g_dev);
    say("exit: device destroyed");
    SDL_DestroyWindow(g_win);
    SDL_Quit();
    say("exit: SDL_Quit done, returning from main");
    return 0;
}
