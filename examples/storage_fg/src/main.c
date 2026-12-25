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
 *   C7  the same for a storage texture, after a draw that bound one: runs by itself
 *   C8  HOME inside a pass with two color targets and a depth buffer (MEM2): both targets and the depth test survive.
 *       First run by itself without HOME, as a control of the case.
 *   C9  like C8 without the depth buffer
 *   C10 HOME inside a pass with a custom viewport and scissor: 5/5. First run by itself without HOME, as a control.
 *
 * C3, C4, C5, C8, C9 and C10 open the HOME menu inside a render pass: a driver that does not handle it can hang the GPU. Every step is appended to sd:/storage_fg.txt before it runs.
 * Keys: A/B/X/Y continue, + runs a dangerous case, - skips it.
 */
#include <SDL3/SDL.h>
#include <coreinit/debug.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "bars_gsh.h"
#include "fetch_gsh.h"
#include "pull_gsh.h"
#include "mrt_gsh.h"   /* copy of test/wiiu/gpu_suite in the SDL tree */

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
static char g_c6[40] = "C6 unbound buffer       -";
static char g_c7[40] = "C7 unbound texture      -";
static char g_c8[40] = "C8 MRT+depth HOME       -";
static char g_c8ctl[40] = "C8 control (no HOME)    -";
static char g_c9[40] = "C9 MRT HOME, no depth   -";
static char g_c10[40] = "C10 viewport HOME       -";
static char g_c10ctl[40] = "C10 control (no HOME)   -";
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
        SDL_RenderDebugTextFormat(g_soft, 8, 18.0f + 8.0f * i, "%-23s %s", k_case[i], g_result[i]);
    }
    const char *more[] = {g_c4, g_c5, g_c6, g_c7, g_c8ctl, g_c8, g_c9, g_c10ctl, g_c10};
    for (int i = 0; i < 9; i++) {
        SDL_RenderDebugText(g_soft, 8, 18.0f + 8.0f * (NCASE + i), more[i]);
    }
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
        SDL_strlcpy(g_c6, "C6 unbound buffer       NOT CHECKED", sizeof(g_c6));
    } else {
        int black = 0;
        for (int bar = 0; bar < 8; bar++) {
            black += px_is(img, bar * 16 + 8, RT_H / 2, 0, 0, 0, 3);
        }
        SDL_snprintf(g_c6, sizeof(g_c6), "C6 unbound buffer       %s %d/8", black == 8 ? "PASS" : "FAIL", black);
        SDL_free(img);
    }
    say("%s", g_c6);
    SDL_ReleaseGPUTexture(g_dev, rt);
}

/* C7: draws with a storage texture bound, then in a new pass with the same slot unbound: it must read zeros. */
static void case_unbound_texture(void)
{
    Uint8 texels[8][4];
    for (int i = 0; i < 8; i++) {
        for (int k = 0; k < 3; k++) {
            texels[i][k] = (Uint8)(k_table[i][k] * 255 + 0.5f);
        }
        texels[i][3] = 255;
    }
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_GRAPHICS_STORAGE_READ;
    ti.width = 8;
    ti.height = 1;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    SDL_GPUTexture *st = SDL_CreateGPUTexture(g_dev, &ti);
    SDL_GPUTransferBufferCreateInfo tbi = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, sizeof(texels), 0};
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(g_dev, &tbi);
    SDL_memcpy(SDL_MapGPUTransferBuffer(g_dev, tb, false), texels, sizeof(texels));
    SDL_UnmapGPUTransferBuffer(g_dev, tb);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g_dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTextureTransferInfo src = {tb, 0, 0, 0};
    SDL_GPUTextureRegion dst = {st, 0, 0, 0, 0, 0, 8, 1, 1};
    SDL_UploadToGPUTexture(cp, &src, &dst, false);
    SDL_EndGPUCopyPass(cp);
    wait_fence(cb);
    SDL_ReleaseGPUTransferBuffer(g_dev, tb);

    SDL_GPUGraphicsPipeline *p = mk_pipe(mk_shader(fetch_gsh, fetch_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 0, 0),
                                         mk_shader(fetch_gsh, fetch_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1, 0));
    int bound = -1, black = -1;
    say("C7: drawing with a storage texture, then without it");
    for (int pass = 0; pass < 2; pass++) {
        SDL_GPUTexture *rt = mk_rt();
        SDL_GPUColorTargetInfo ct;
        SDL_zero(ct);
        ct.texture = rt;
        ct.clear_color = (SDL_FColor){0.25f, 0.25f, 0.25f, 1};
        ct.load_op = SDL_GPU_LOADOP_CLEAR;
        ct.store_op = SDL_GPU_STOREOP_STORE;
        cb = SDL_AcquireGPUCommandBuffer(g_dev);
        SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
        SDL_BindGPUGraphicsPipeline(rp, p);
        if (pass == 0) {
            SDL_BindGPUFragmentStorageTextures(rp, 0, &st, 1);
        }
        SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0);
        SDL_EndGPURenderPass(rp);
        wait_fence(cb);
        Uint8 *img = download_rt(rt);
        if (img && pass == 0) {
            bound = bars_ok(img, RT_H / 2);
        } else if (img) {
            black = 0;
            for (int bar = 0; bar < 8; bar++) {
                black += px_is(img, bar * 16 + 8, RT_H / 2, 0, 0, 0, 3);
            }
        }
        SDL_free(img);
        SDL_ReleaseGPUTexture(g_dev, rt);
    }
    if (bound < 0 || black < 0) {
        SDL_strlcpy(g_c7, "C7 unbound texture      NOT CHECKED", sizeof(g_c7));
    } else {
        SDL_snprintf(g_c7, sizeof(g_c7), "C7 unbound texture      %s %d+%d/8", bound == 8 && black == 8 ? "PASS" : "FAIL", bound, black);
    }
    say("%s", g_c7);
}

typedef struct { float x, y, z, r, g, b, a; } Vtx;

static void quad(Vtx *v, float x0, float x1, float z, float r, float g)
{
    const float c[6][2] = {{x0, -1}, {x1, -1}, {x1, 1}, {x0, -1}, {x1, 1}, {x0, 1}};
    for (int i = 0; i < 6; i++) {
        v[i] = (Vtx){c[i][0], c[i][1], z, r, g, 0, 1};
    }
}

/* C8: a near red quad on the left half, HOME, then a farther green quad over everything. The depth buffer keeps the
 * left half red; the second target holds 1 - color (cyan and magenta). */
/* Without the depth buffer the far quad only covers the right half, so the expected colors are the same. */
static void case_mrt(bool use_depth, bool home, char *line, const char *label)
{
    Vtx v[12];
    quad(v, -1, 0, 0.3f, 1, 0);
    quad(v + 6, use_depth ? -1 : 0, 1, 0.7f, 0, 1);
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));

    SDL_GPUVertexBufferDescription vbd = {0, sizeof(Vtx), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    SDL_GPUVertexAttribute at[2] = {{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0}, {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 12}};
    SDL_GPUColorTargetDescription cd[2];
    SDL_zeroa(cd);
    cd[0].format = cd[1].format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    SDL_GPUShaderCreateInfo si;
    SDL_GPUShader *sh[2];
    for (int i = 0; i < 2; i++) {
        SDL_zero(si);
        si.code = mrt_gsh;
        si.code_size = mrt_gsh_len;
        si.entrypoint = "main";
        si.format = SDL_GPU_SHADERFORMAT_PRIVATE;
        si.stage = i ? SDL_GPU_SHADERSTAGE_FRAGMENT : SDL_GPU_SHADERSTAGE_VERTEX;
        si.num_uniform_buffers = 1;
        sh[i] = SDL_CreateGPUShader(g_dev, &si);
    }
    SDL_GPUGraphicsPipelineCreateInfo pi;
    SDL_zero(pi);
    pi.vertex_shader = sh[0];
    pi.fragment_shader = sh[1];
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.rasterizer_state.enable_depth_clip = true;
    pi.vertex_input_state.vertex_buffer_descriptions = &vbd;
    pi.vertex_input_state.num_vertex_buffers = 1;
    pi.vertex_input_state.vertex_attributes = at;
    pi.vertex_input_state.num_vertex_attributes = 2;
    pi.depth_stencil_state.enable_depth_test = use_depth;
    pi.depth_stencil_state.enable_depth_write = use_depth;
    pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS;
    pi.target_info.color_target_descriptions = cd;
    pi.target_info.num_color_targets = 2;
    pi.target_info.has_depth_stencil_target = use_depth;
    pi.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    SDL_GPUGraphicsPipeline *p = SDL_CreateGPUGraphicsPipeline(g_dev, &pi);

    SDL_GPUTexture *rt[2] = {mk_rt_in("mem2"), mk_rt_in("mem2")};
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    ti.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    ti.width = RT_W;
    ti.height = RT_H;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    SDL_SetHint("SDL_GPU_GX2_RT_MEMORY", "mem2");
    SDL_GPUTexture *depth = SDL_CreateGPUTexture(g_dev, &ti);
    SDL_SetHint("SDL_GPU_GX2_RT_MEMORY", "auto");
    if (!p || !depth || !rt[0] || !rt[1] || !vb) {
        SDL_snprintf(line, 40, "%-23s SETUP FAILED", label);
        say("%s: %s", line, SDL_GetError());
        return;
    }

    for (int f = 0; home && f < 3; f++) {
        show("NOW: press HOME, then close the", "HOME menu (do NOT close the app).", "Times out in 30 s.");
    }
    say("%s: pass open%s", label, home ? ", waiting for HOME" : "");
    SDL_GPUColorTargetInfo ct[2];
    SDL_zeroa(ct);
    for (int i = 0; i < 2; i++) {
        ct[i].texture = rt[i];
        ct[i].clear_color = (SDL_FColor){0.25f, 0.25f, 0.25f, 1};
        ct[i].load_op = SDL_GPU_LOADOP_CLEAR;
        ct[i].store_op = SDL_GPU_STOREOP_STORE;
    }
    SDL_GPUDepthStencilTargetInfo ds;
    SDL_zero(ds);
    ds.texture = depth;
    ds.clear_depth = 1.0f;
    ds.load_op = SDL_GPU_LOADOP_CLEAR;
    ds.store_op = SDL_GPU_STOREOP_DONT_CARE;
    ds.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    ds.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    static const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    static const float white[4] = {1, 1, 1, 1};
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g_dev);
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, ct, 2, use_depth ? &ds : NULL);
    SDL_BindGPUGraphicsPipeline(rp, p);
    const SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    SDL_PushGPUVertexUniformData(cb, 0, identity, sizeof(identity));
    SDL_PushGPUFragmentUniformData(cb, 0, white, sizeof(white));
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    bool went = !home;
    if (home) {
        const int before = g_returns;
        const Uint64 limit = SDL_GetTicks() + 30000;
        while (g_returns == before && !g_quit && SDL_GetTicks() < limit) {
            SDL_PumpEvents();
            SDL_Delay(16);
        }
        went = g_returns != before;
    }
    say("%s: drawing the far quad%s", label, went ? "" : " (no HOME round trip)");
    SDL_DrawGPUPrimitives(rp, 6, 1, 6, 0);
    SDL_EndGPURenderPass(rp);
    say("%s: submitting", label);
    wait_fence(cb);
    say("%s: GPU finished", label);

    static const int want[2][2][3] = {{{255, 0, 0}, {0, 255, 0}}, {{0, 255, 255}, {255, 0, 255}}};
    int ok = 0;
    bool checked = true;
    for (int t = 0; t < 2; t++) {
        Uint8 *img = download_rt(rt[t]);
        if (!img) {
            checked = false;
            continue;
        }
        for (int side = 0; side < 2; side++) {
            const int x = side ? 3 * RT_W / 4 : RT_W / 4;
            const Uint8 *got = img + ((size_t)(RT_H / 2) * RT_W + x) * 4;
            say("%s: target %d %s: (%d,%d,%d)", label, t, side ? "right" : "left", got[0], got[1], got[2]);
            ok += px_is(img, x, RT_H / 2, want[t][side][0], want[t][side][1], want[t][side][2], 3);
        }
        SDL_free(img);
    }
    if (!went) {
        SDL_snprintf(line, 40, "%-23s NOT RUN", label);
    } else if (!checked) {
        SDL_snprintf(line, 40, "%-23s NOT CHECKED", label);
    } else {
        SDL_snprintf(line, 40, "%-23s %s %d/4", label, ok == 4 ? "PASS" : "FAIL", ok);
    }
    say("%s", line);
}

/* C10: a viewport and a scissor that only partly overlap are set, then HOME, then a quad that fills the viewport.
 * Only the intersection may be red: a lost viewport or a lost scissor paints one of the gray probes. */
static void case_viewport(bool home, char *line, const char *label)
{
    Vtx v[6];
    quad(v, -1, 1, 0.5f, 1, 0);
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUVertexBufferDescription vbd = {0, sizeof(Vtx), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    SDL_GPUVertexAttribute at[2] = {{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0}, {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 12}};
    SDL_GPUColorTargetDescription cd;
    SDL_zero(cd);
    cd.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    SDL_GPUShader *sh[2];
    for (int i = 0; i < 2; i++) {
        SDL_GPUShaderCreateInfo si;
        SDL_zero(si);
        si.code = mrt_gsh;
        si.code_size = mrt_gsh_len;
        si.entrypoint = "main";
        si.format = SDL_GPU_SHADERFORMAT_PRIVATE;
        si.stage = i ? SDL_GPU_SHADERSTAGE_FRAGMENT : SDL_GPU_SHADERSTAGE_VERTEX;
        si.num_uniform_buffers = 1;
        sh[i] = SDL_CreateGPUShader(g_dev, &si);
    }
    SDL_GPUGraphicsPipelineCreateInfo pi;
    SDL_zero(pi);
    pi.vertex_shader = sh[0];
    pi.fragment_shader = sh[1];
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.vertex_input_state.vertex_buffer_descriptions = &vbd;
    pi.vertex_input_state.num_vertex_buffers = 1;
    pi.vertex_input_state.vertex_attributes = at;
    pi.vertex_input_state.num_vertex_attributes = 2;
    pi.target_info.color_target_descriptions = &cd;
    pi.target_info.num_color_targets = 1;
    SDL_GPUGraphicsPipeline *p = SDL_CreateGPUGraphicsPipeline(g_dev, &pi);
    SDL_GPUTexture *rt = mk_rt_in("mem2");
    if (!p || !rt || !vb) {
        SDL_snprintf(line, 40, "%-23s SETUP FAILED", label);
        say("%s: %s", line, SDL_GetError());
        return;
    }

    for (int f = 0; home && f < 3; f++) {
        show("NOW: press HOME, then close the", "HOME menu (do NOT close the app).", "Times out in 30 s.");
    }
    say("%s: pass open%s", label, home ? ", waiting for HOME" : "");
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = rt;
    ct.clear_color = (SDL_FColor){0.25f, 0.25f, 0.25f, 1};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    static const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    static const float white[4] = {1, 1, 1, 1};
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g_dev);
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
    SDL_BindGPUGraphicsPipeline(rp, p);
    const SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    SDL_PushGPUVertexUniformData(cb, 0, identity, sizeof(identity));
    SDL_PushGPUFragmentUniformData(cb, 0, white, sizeof(white));
    const SDL_GPUViewport vp = {32, 16, 64, 64, 0, 1};
    const SDL_Rect sc = {48, 0, 80, 128};
    SDL_SetGPUViewport(rp, &vp);
    SDL_SetGPUScissor(rp, &sc);
    bool went = !home;
    if (home) {
        const int before = g_returns;
        const Uint64 limit = SDL_GetTicks() + 30000;
        while (g_returns == before && !g_quit && SDL_GetTicks() < limit) {
            SDL_PumpEvents();
            SDL_Delay(16);
        }
        went = g_returns != before;
    }
    say("%s: drawing%s", label, went ? "" : " (no HOME round trip)");
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    say("%s: submitting", label);
    wait_fence(cb);
    say("%s: GPU finished", label);

    /* x, y, red expected */
    static const int probe[5][3] = {{64, 48, 1}, {40, 48, 0}, {112, 48, 0}, {64, 8, 0}, {64, 100, 0}};
    Uint8 *img = download_rt(rt);
    int ok = 0;
    for (int i = 0; img && i < 5; i++) {
        const int x = probe[i][0], y = probe[i][1];
        const Uint8 *got = img + ((size_t)y * RT_W + x) * 4;
        say("%s: (%d,%d) = (%d,%d,%d)", label, x, y, got[0], got[1], got[2]);
        ok += probe[i][2] ? px_is(img, x, y, 255, 0, 0, 3) : px_is(img, x, y, 64, 64, 64, 3);
    }
    if (!went) {
        SDL_snprintf(line, 40, "%-23s NOT RUN", label);
    } else if (!img) {
        SDL_snprintf(line, 40, "%-23s NOT CHECKED", label);
    } else {
        SDL_snprintf(line, 40, "%-23s %s %d/5", label, ok == 5 ? "PASS" : "FAIL", ok);
    }
    SDL_free(img);
    say("%s", line);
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
    case_unbound_texture();
    case_mrt(true, false, g_c8ctl, "C8 control (no HOME)");
    case_viewport(false, g_c10ctl, "C10 control (no HOME)");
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

    if (!g_quit && wait_key("C8 CAN HANG THE CONSOLE (then hold", "POWER to turn it off).",
                            "+ run it     - skip it", true) == KEY_RUN) {
        case_mrt(true, true, g_c8, "C8 MRT+depth HOME");
    }

    if (!g_quit && wait_key("C9 CAN HANG THE CONSOLE (then hold", "POWER to turn it off).",
                            "+ run it     - skip it", true) == KEY_RUN) {
        case_mrt(false, true, g_c9, "C9 MRT HOME, no depth");
    }

    if (!g_quit && wait_key("C10 CAN HANG THE CONSOLE (then hold", "POWER to turn it off).",
                            "+ run it     - skip it", true) == KEY_RUN) {
        case_viewport(true, g_c10, "C10 viewport HOME");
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
