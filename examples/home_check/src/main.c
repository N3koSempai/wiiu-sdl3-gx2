/* GPU work issued without the foreground. The application runs ProcUI itself; while the HOME menu is open only threads on
 * core 2 run, so a worker thread there does the work (the main thread is suspended meanwhile).
 *
 * Round 1: the screen is GRAY. Open HOME, wait three seconds, go back. The screen turns GREEN (all passed) or RED.
 * Round 2: open HOME again, wait three seconds, close the application from the HOME menu (work is still queued then).
 * Results go to sd:/home_check.txt. */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <coreinit/foreground.h>
#include <coreinit/thread.h>
#include <proc_ui/procui.h>
#include <stdio.h>
#include <stdlib.h>

#include "col_gsh.h"

/* home_probe: the same checks, plus a heartbeat that shows when the application gets CPU without the foreground */
#if defined(HOME_FAIL)
#define LOG_FILE "fs:/vol/external01/home_fail.txt"
#elif defined(HOME_PROBE)
#define LOG_FILE "fs:/vol/external01/home_probe.txt"
#else
#define LOG_FILE "fs:/vol/external01/home_check.txt"
#endif

typedef struct
{
    float x, y, z, r, g, b, a;
} Vtx;

static SDL_GPUDevice *dev;
static int failures;

static void note(const char *fmt, ...)
{
    FILE *f = fopen(LOG_FILE, "a");
    if (f) {
        va_list ap;
        va_start(ap, fmt);
        fprintf(f, "%llu ms: ", (unsigned long long)SDL_GetTicks());
        vfprintf(f, fmt, ap);
        fputc('\n', f);
        va_end(ap);
        fclose(f);
    }
}

static void check(bool ok, const char *what)
{
    note("%s %s", ok ? "PASS" : "FAIL", what);
    failures += !ok;
}

static void SDLCALL to_file(void *u, int category, SDL_LogPriority priority, const char *msg)
{
    (void)u;
    (void)category;
    if (priority >= SDL_LOG_PRIORITY_WARN) {
        note("log: %s", msg);
    }
}

static void save_callback(void)
{
    OSSavesDone_ReadyToRelease();
}

static SDL_GPUGraphicsPipeline *pipeline(SDL_GPUSampleCount samples, bool a2c)
{
    SDL_GPUShaderCreateInfo ci;
    SDL_zero(ci);
    ci.code = col_gsh;
    ci.code_size = col_gsh_len;
    ci.entrypoint = "main";
    ci.format = SDL_GPU_SHADERFORMAT_PRIVATE;
    ci.num_uniform_buffers = 1;
    ci.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    SDL_GPUShader *vs = SDL_CreateGPUShader(dev, &ci);
    ci.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    SDL_GPUShader *fs = SDL_CreateGPUShader(dev, &ci);
    SDL_GPUVertexBufferDescription vb = {0, sizeof(Vtx), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    SDL_GPUVertexAttribute at[2] = {{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0}, {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 12}};
    SDL_GPUColorTargetDescription cd;
    SDL_zero(cd);
    cd.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    SDL_GPUGraphicsPipelineCreateInfo pi;
    SDL_zero(pi);
    pi.vertex_shader = vs;
    pi.fragment_shader = fs;
    pi.vertex_input_state.vertex_buffer_descriptions = &vb;
    pi.vertex_input_state.num_vertex_buffers = 1;
    pi.vertex_input_state.vertex_attributes = at;
    pi.vertex_input_state.num_vertex_attributes = 2;
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.rasterizer_state.enable_depth_clip = true;
    pi.multisample_state.sample_count = samples;
    pi.multisample_state.enable_alpha_to_coverage = a2c;
    pi.target_info.color_target_descriptions = &cd;
    pi.target_info.num_color_targets = 1;
    SDL_GPUGraphicsPipeline *p = SDL_CreateGPUGraphicsPipeline(dev, &pi);
    SDL_ReleaseGPUShader(dev, vs);
    SDL_ReleaseGPUShader(dev, fs);
    return p;
}

static SDL_GPUTexture *texture(Uint32 size, Uint32 levels, SDL_GPUSampleCount samples, SDL_GPUTextureUsageFlags usage)
{
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = usage;
    ti.width = ti.height = size;
    ti.layer_count_or_depth = 1;
    ti.num_levels = levels;
    ti.sample_count = samples;
    return SDL_CreateGPUTexture(dev, &ti);
}

static SDL_GPUTransferBuffer *transfer(SDL_GPUTransferBufferUsage usage, Uint32 size)
{
    SDL_GPUTransferBufferCreateInfo ci = {usage, size, 0};
    return SDL_CreateGPUTransferBuffer(dev, &ci);
}

/* one triangle that covers the whole viewport */
static SDL_GPUBuffer *triangle(SDL_GPUCopyPass *cp, float r, float g, float b, float a)
{
    const Vtx v[3] = {{-1, -1, 0.5f, r, g, b, a}, {3, -1, 0.5f, r, g, b, a}, {-1, 3, 0.5f, r, g, b, a}};
    SDL_GPUBufferCreateInfo bi = {SDL_GPU_BUFFERUSAGE_VERTEX, sizeof(v), 0};
    SDL_GPUBuffer *vb = SDL_CreateGPUBuffer(dev, &bi);
    SDL_GPUTransferBuffer *tb = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, sizeof(v));
    SDL_memcpy(SDL_MapGPUTransferBuffer(dev, tb, false), v, sizeof(v));
    SDL_UnmapGPUTransferBuffer(dev, tb);
    SDL_GPUTransferBufferLocation from = {tb, 0};
    SDL_GPUBufferRegion to = {vb, 0, sizeof(v)};
    SDL_UploadToGPUBuffer(cp, &from, &to, false);
    SDL_ReleaseGPUTransferBuffer(dev, tb);
    return vb;
}

static void draw(SDL_GPUCommandBuffer *cb, SDL_GPURenderPass *rp, SDL_GPUGraphicsPipeline *p, SDL_GPUBuffer *vb)
{
    const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const float white[4] = {1, 1, 1, 1};
    SDL_GPUBufferBinding bind = {vb, 0};
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_BindGPUVertexBuffers(rp, 0, &bind, 1);
    SDL_PushGPUVertexUniformData(cb, 0, identity, sizeof(identity));
    SDL_PushGPUFragmentUniformData(cb, 0, white, sizeof(white));
    SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0);
}

static SDL_GPURenderPass *begin(SDL_GPUCommandBuffer *cb, SDL_GPUTexture *t, SDL_GPULoadOp load, float r, float g, float b,
                                SDL_GPUTexture *resolve)
{
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = t;
    ct.clear_color = (SDL_FColor){r, g, b, 1.0f};
    ct.load_op = load;
    ct.store_op = resolve ? SDL_GPU_STOREOP_RESOLVE : SDL_GPU_STOREOP_STORE;
    ct.resolve_texture = resolve;
    return SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
}

static void queue_download(SDL_GPUCopyPass *cp, SDL_GPUTexture *t, Uint32 mip, Uint32 size, SDL_GPUTransferBuffer *tb, Uint32 offset)
{
    SDL_GPUTextureRegion from = {t, mip, 0, 0, 0, 0, size, size, 1};
    SDL_GPUTextureTransferInfo to = {tb, offset, size, size};
    SDL_DownloadFromGPUTexture(cp, &from, &to);
}

static bool pixel(SDL_GPUTransferBuffer *tb, Uint32 offset, Uint32 width, Uint32 x, Uint32 y, int r, int g, int b, const char *what)
{
    const Uint8 *p = (const Uint8 *)SDL_MapGPUTransferBuffer(dev, tb, false) + offset + ((size_t)y * width + x) * 4;
    const bool ok = SDL_abs(p[0] - r) <= 2 && SDL_abs(p[1] - g) <= 2 && SDL_abs(p[2] - b) <= 2;
    if (!ok) {
        note("%s: got %u,%u,%u expected %d,%d,%d", what, p[0], p[1], p[2], r, g, b);
    }
    SDL_UnmapGPUTransferBuffer(dev, tb);
    check(ok, what);
    return ok;
}

/* ---------- alpha to coverage, in the foreground ---------- */

static void a2c_check(void)
{
    SDL_GPUTexture *ms = texture(64, 1, SDL_GPU_SAMPLECOUNT_4, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
    SDL_GPUTexture *out = texture(64, 1, SDL_GPU_SAMPLECOUNT_1, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER);
    SDL_GPUTransferBuffer *down = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, 64 * 64 * 4 * 2);
    SDL_GPUGraphicsPipeline *with = pipeline(SDL_GPU_SAMPLECOUNT_4, true), *without = pipeline(SDL_GPU_SAMPLECOUNT_4, false);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUBuffer *vb = triangle(cp, 1.0f, 1.0f, 1.0f, 0.5f);
    SDL_EndGPUCopyPass(cp);
    for (int i = 0; i < 2; i++) {
        SDL_GPURenderPass *rp = begin(cb, ms, SDL_GPU_LOADOP_CLEAR, 0, 0, 0, out);
        draw(cb, rp, i == 0 ? with : without, vb);
        SDL_EndGPURenderPass(rp);
        cp = SDL_BeginGPUCopyPass(cb);
        queue_download(cp, out, 0, 64, down, i * 64 * 64 * 4);
        SDL_EndGPUCopyPass(cp);
    }
    SDL_SubmitGPUCommandBuffer(cb);
    SDL_WaitForGPUIdle(dev);
    pixel(down, 0, 64, 32, 32, 128, 128, 128, "alpha to coverage: half the samples at alpha 0.5");
    pixel(down, 64 * 64 * 4, 64, 32, 32, 255, 255, 255, "alpha to coverage: off again in the next pipeline");
    SDL_ReleaseGPUTexture(dev, ms);
    SDL_ReleaseGPUTexture(dev, out);
    SDL_ReleaseGPUTransferBuffer(dev, down);
    SDL_ReleaseGPUBuffer(dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(dev, with);
    SDL_ReleaseGPUGraphicsPipeline(dev, without);
}

/* ---------- the background work ---------- */

#define P 200, 100, 50
#define Q 10, 220, 30
#define LEVEL0 (64 * 64 * 4)
#define LEVEL1 (32 * 32 * 4)

typedef struct
{
    SDL_GPUTexture *stays;     /* render target in MEM2, bound last before HOME: a dropped pass must not reach it */
    SDL_GPUTexture *b;         /* copy destination, mipmapped */
    SDL_GPUTexture *mem1;      /* render target created in the background */
    SDL_GPUTransferBuffer *down, *again;
    SDL_GPUGraphicsPipeline *pipe;
    SDL_GPUBuffer *green, *red;
    SDL_GPUCommandBuffer *open_cb;   /* holds a render pass begun in the background */
    SDL_GPURenderPass *open_pass;
    SDL_GPUFence *fence;
    SDL_GPUTransferBuffer *dep;   /* what was made from the queued download */
} Work;

static void background_work(Work *w)
{
    w->b = texture(64, 2, SDL_GPU_SAMPLECOUNT_1, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER);
    SDL_GPUTexture *a = texture(64, 1, SDL_GPU_SAMPLECOUNT_1, SDL_GPU_TEXTUREUSAGE_SAMPLER);
    SDL_SetHint("SDL_GPU_GX2_RT_MEMORY", "auto");
    w->mem1 = texture(64, 1, SDL_GPU_SAMPLECOUNT_1, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
    w->down = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, LEVEL0 + LEVEL1 + LEVEL0);
    w->again = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, LEVEL1 + LEVEL0 + LEVEL0);
    w->pipe = pipeline(SDL_GPU_SAMPLECOUNT_1, false);
    SDL_GPUTransferBuffer *up = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, LEVEL0);
    check(a && w->b && w->mem1 && w->down && w->again && w->pipe && up, "resources created in the background");

    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    w->green = triangle(cp, 0, 1, 0, 1);
    w->red = triangle(cp, 1, 0, 0, 1);

    /* full upload, then a partial one; the transfer buffer is overwritten after each call */
    const Uint8 colors[2][4] = {{P, 255}, {Q, 255}};
    const Uint32 sizes[2] = {64, 32};
    for (int i = 0; i < 2; i++) {
        Uint8 *texels = (Uint8 *)SDL_MapGPUTransferBuffer(dev, up, false);
        for (Uint32 k = 0; k < sizes[i] * sizes[i]; k++) {
            SDL_memcpy(texels + k * 4, colors[i], 4);
        }
        SDL_UnmapGPUTransferBuffer(dev, up);
        SDL_GPUTextureTransferInfo from = {up, 0, sizes[i], sizes[i]};
        SDL_GPUTextureRegion to = {a, 0, 0, 0, 0, 0, sizes[i], sizes[i], 1};
        SDL_UploadToGPUTexture(cp, &from, &to, false);
        SDL_memset(SDL_MapGPUTransferBuffer(dev, up, false), 0x55, LEVEL0);
        SDL_UnmapGPUTransferBuffer(dev, up);
    }

    SDL_GPUTextureLocation src = {a, 0, 0, 0, 0, 0}, dst = {w->b, 0, 0, 0, 0, 0};
    SDL_CopyGPUTextureToTexture(cp, &src, &dst, 64, 64, 1, false);
    SDL_ReleaseGPUTexture(dev, a);   /* with the uploads and the copy still queued */
    SDL_ReleaseGPUTransferBuffer(dev, up);
    SDL_EndGPUCopyPass(cp);
    SDL_GenerateMipmapsForGPUTexture(cb, w->b);
    cp = SDL_BeginGPUCopyPass(cb);
    queue_download(cp, w->b, 0, 64, w->down, 0);
    queue_download(cp, w->b, 1, 32, w->down, LEVEL0);

    /* the destination of that download as the source of uploads, and the buffer work behind it */
    SDL_GPUTexture *d = texture(64, 1, SDL_GPU_SAMPLECOUNT_1, SDL_GPU_TEXTUREUSAGE_SAMPLER);
    w->dep = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, LEVEL0 * 3);
    SDL_GPUBufferCreateInfo bi;
    SDL_zero(bi);
    bi.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    bi.size = LEVEL0;
    SDL_GPUBuffer *first = SDL_CreateGPUBuffer(dev, &bi), *second = SDL_CreateGPUBuffer(dev, &bi);
    SDL_GPUBuffer *third = SDL_CreateGPUBuffer(dev, &bi);
    SDL_GPUTransferBuffer *plain = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, LEVEL0);

    SDL_GPUTextureTransferInfo from_down = {w->down, 0, 64, 64};
    SDL_GPUTextureRegion to_d = {d, 0, 0, 0, 0, 0, 64, 64, 1};
    SDL_UploadToGPUTexture(cp, &from_down, &to_d, false);
    queue_download(cp, d, 0, 64, w->dep, 0);

    SDL_GPUTransferBufferLocation bsrc = {w->down, 0};
    SDL_GPUBufferRegion bdst = {first, 0, LEVEL0};
    SDL_UploadToGPUBuffer(cp, &bsrc, &bdst, false);
    SDL_GPUBufferLocation c1 = {first, 0}, c2 = {second, 0};
    SDL_CopyGPUBufferToBuffer(cp, &c1, &c2, LEVEL0, false);
    SDL_GPUBufferRegion out2 = {second, 0, LEVEL0};
    SDL_GPUTransferBufferLocation at2 = {w->dep, LEVEL0};
    SDL_DownloadFromGPUBuffer(cp, &out2, &at2);

    Uint8 *bytes = (Uint8 *)SDL_MapGPUTransferBuffer(dev, plain, false);
    for (Uint32 k = 0; k < 64 * 64; k++) {
        const Uint8 q[4] = {Q, 255};
        SDL_memcpy(bytes + k * 4, q, 4);
    }
    SDL_UnmapGPUTransferBuffer(dev, plain);
    SDL_GPUTransferBufferLocation psrc = {plain, 0};
    SDL_GPUBufferRegion pdst = {third, 0, LEVEL0};
    SDL_UploadToGPUBuffer(cp, &psrc, &pdst, false);
    SDL_memset(SDL_MapGPUTransferBuffer(dev, plain, false), 0x55, LEVEL0);
    SDL_UnmapGPUTransferBuffer(dev, plain);
    SDL_GPUTransferBufferLocation at3 = {w->dep, LEVEL0 * 2};
    SDL_DownloadFromGPUBuffer(cp, &pdst, &at3);

    SDL_ReleaseGPUTexture(dev, d);        /* all of them with work still queued */
    SDL_ReleaseGPUBuffer(dev, first);
    SDL_ReleaseGPUBuffer(dev, second);
    SDL_ReleaseGPUBuffer(dev, third);
    SDL_ReleaseGPUTransferBuffer(dev, plain);
    SDL_EndGPUCopyPass(cp);
    w->fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);

    check(!SDL_QueryGPUFence(dev, w->fence), "fence of a queued download: not signaled");
    check(!SDL_WaitForGPUFences(dev, true, &w->fence, 1), "fence of a queued download: waiting returns false");
    check(!SDL_WaitForGPUIdle(dev), "SDL_WaitForGPUIdle with a queued download returns false");

    w->open_cb = SDL_AcquireGPUCommandBuffer(dev);
    w->open_pass = begin(w->open_cb, w->mem1, SDL_GPU_LOADOP_CLEAR, 0, 0, 0, NULL);
    note("background work issued");
}

static __attribute__((unused)) void verify(Work *w)
{
    /* the pass begun in the background: nothing of it may be drawn anywhere */
    draw(w->open_cb, w->open_pass, w->pipe, w->red);
    SDL_EndGPURenderPass(w->open_pass);
    SDL_SubmitGPUCommandBuffer(w->open_cb);

    check(SDL_WaitForGPUFences(dev, true, &w->fence, 1), "fence signaled after returning");
    SDL_ReleaseGPUFence(dev, w->fence);
    pixel(w->down, 0, 64, 4, 4, Q, "partial upload, then copy");
    pixel(w->down, 0, 64, 48, 48, P, "full upload, then copy");
    pixel(w->down, LEVEL0, 32, 4, 4, Q, "mipmaps");
    pixel(w->down, LEVEL0, 32, 24, 24, P, "mipmaps, rest of the level");
    pixel(w->dep, 0, 64, 4, 4, Q, "upload from a queued download");
    pixel(w->dep, 0, 64, 48, 48, P, "upload from a queued download, rest");
    pixel(w->dep, LEVEL0, 64, 4, 4, Q, "buffer upload from a queued download, copy, download");
    pixel(w->dep, LEVEL0, 64, 48, 48, P, "buffer upload from a queued download, copy, download, rest");
    pixel(w->dep, LEVEL0 * 2, 64, 48, 48, Q, "buffer upload behind a download keeps what it was given");

    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    queue_download(cp, w->b, 1, 32, w->again, 0);
    queue_download(cp, w->stays, 0, 64, w->again, LEVEL1);
    SDL_EndGPUCopyPass(cp);
    /* shader, pipeline and buffer made in the background, into a MEM1 target made there too */
    SDL_GPURenderPass *rp = begin(cb, w->mem1, SDL_GPU_LOADOP_CLEAR, 0, 0, 0, NULL);
    draw(cb, rp, w->pipe, w->green);
    SDL_EndGPURenderPass(rp);
    cp = SDL_BeginGPUCopyPass(cb);
    queue_download(cp, w->mem1, 0, 64, w->again, LEVEL1 + LEVEL0);
    SDL_EndGPUCopyPass(cp);
    SDL_SubmitGPUCommandBuffer(cb);
    SDL_WaitForGPUIdle(dev);
    pixel(w->again, 0, 32, 4, 4, Q, "dropped pass did not draw on the last replayed target");
    pixel(w->again, LEVEL1, 64, 32, 32, 0, 0, 255, "dropped pass did not draw on the target bound before HOME");
    pixel(w->again, LEVEL1 + LEVEL0, 64, 32, 32, 0, 255, 0, "pipeline, buffer and target created in the background");
}

#ifdef HOME_FAIL
/* Takes all of MEM2 after the download is queued, so that it cannot run on the way back. */
static void *hog[8192];
static int hogs;

static void eat_memory(void)
{
    /* down to chunks smaller than the surface the download needs (16 KiB) */
    const size_t sizes[3] = {1 << 20, 64 << 10, 8 << 10};
    note("taking all the memory");
    for (int i = 0; i < 3; i++) {
        while (hogs < 8192 && (hog[hogs] = malloc(sizes[i])) != NULL) {
            hogs++;
        }
    }
}

static void verify_failure(Work *w)
{
    const bool waited = SDL_WaitForGPUFences(dev, true, &w->fence, 1);
    char error[128];
    SDL_strlcpy(error, waited ? "true" : SDL_GetError(), sizeof(error));
    const int taken = hogs;
    while (hogs) {
        free(hog[--hogs]);
    }
    note("wait: %s (%d blocks had been taken)", error, taken);
    draw(w->open_cb, w->open_pass, w->pipe, w->red);
    SDL_EndGPURenderPass(w->open_pass);
    SDL_SubmitGPUCommandBuffer(w->open_cb);
    check(!waited, "failed download: waiting on its fence returns false");
    check(SDL_QueryGPUFence(dev, w->fence), "failed download: the fence does not stay pending for ever");
    check(!SDL_WaitForGPUIdle(dev), "failed download: SDL_WaitForGPUIdle returns false once");
    check(SDL_WaitForGPUIdle(dev), "and true after that");

    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    queue_download(cp, w->b, 0, 64, w->down, 0);
    SDL_EndGPUCopyPass(cp);
    SDL_GPUFence *next = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
    check(SDL_WaitForGPUFences(dev, true, &next, 1), "the next download is fine");
    SDL_ReleaseGPUFence(dev, next);
    SDL_ReleaseGPUFence(dev, w->fence);
}
#endif

/* ---------- the worker on core 2 ---------- */

static Work w;
static SDL_AtomicInt released, finished, stop;

static uint32_t release_callback(void *context)
{
    (void)context;
    SDL_AddAtomicInt(&released, 1);
#ifdef HOME_PROBE
    note("release callback");
#endif
    return 0;
}

#ifdef HOME_PROBE
static SDL_AtomicInt acquired;
static OSThread probe_thread;
static uint8_t probe_stack[256 * 1024] __attribute__((aligned(16)));

static uint32_t acquire_callback(void *context)
{
    (void)context;
    SDL_AddAtomicInt(&acquired, 1);
    note("acquire callback");
    return 0;
}

/* Created on core 2. While the foreground is released it writes a line every half second, and two seconds in it does the work. */
static int probe(int argc, void *argv)
{
    (void)argc;
    (void)argv;
    int seen = 0, beat = 0;
    Uint64 since = 0;
    bool done = false;
    while (!SDL_GetAtomicInt(&stop)) {
        const int n = SDL_GetAtomicInt(&released);
        if (n != seen) {
            seen = n;
            beat = 0;
            done = false;
            since = SDL_GetTicks();
        }
        if (n > SDL_GetAtomicInt(&acquired)) {
            note("beat %d, %llu ms after the release", ++beat, (unsigned long long)(SDL_GetTicks() - since));
            if (!done && n <= 2 && SDL_GetTicks() - since >= 2000) {
                done = true;
                note("--- work starts, round %d", n);
                background_work(&w);
#ifdef HOME_FAIL
                if (n == 1) {
                    eat_memory();
                }
#endif
                SDL_SetAtomicInt(&finished, n);
            }
        }
        OSSleepTicks(OSMillisecondsToTicks(500));
    }
    return 0;
}
#endif

static int SDLCALL worker(void *u)
{
    (void)u;
    OSSetThreadAffinity(OSGetCurrentThread(), OS_THREAD_ATTRIB_AFFINITY_CPU2);
    int seen = 0;
    while (!SDL_GetAtomicInt(&stop)) {
        const int n = SDL_GetAtomicInt(&released);
        if (n != seen) {
            seen = n;
            SDL_Delay(1000);   /* the release callbacks have run and the main thread is suspended */
            if (n <= 2) {
                note("--- in the background, round %d", n);
                background_work(&w);
                SDL_SetAtomicInt(&finished, n);
            }
        }
        SDL_Delay(20);
    }
    return 0;
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    ProcUIInit(save_callback);
    SDL_SetLogOutputFunction(to_file, NULL);
    note("start");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        note(SDL_GetError());
        return 1;
    }
    dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_PRIVATE, true, NULL);
    SDL_Window *win = SDL_CreateWindow("HOME check", 1280, 720, 0);
    if (!dev || !win || !SDL_ClaimWindowForGPUDevice(dev, win)) {
        note(SDL_GetError());
        return 1;
    }
    a2c_check();

    ProcUIRegisterCallback(PROCUI_CALLBACK_RELEASE, release_callback, NULL, 200);
#ifdef HOME_PROBE
    ProcUIRegisterCallback(PROCUI_CALLBACK_ACQUIRE, acquire_callback, NULL, 200);
    if (!OSCreateThread(&probe_thread, probe, 0, NULL, probe_stack + sizeof(probe_stack), sizeof(probe_stack), 15,
                        OS_THREAD_ATTRIB_AFFINITY_CPU2)) {
        note("could not create the probe thread");
        return 1;
    }
    OSResumeThread(&probe_thread);
    (void)worker;
#else
    SDL_Thread *thread = SDL_CreateThread(worker, "background", NULL);
#endif
    SDL_SetHint("SDL_GPU_GX2_RT_MEMORY", "mem2");
    w.stays = texture(64, 1, SDL_GPU_SAMPLECOUNT_1, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
    int round = 0;
    bool away = false;
    Uint32 frames = 0;

    for (;;) {
        const ProcUIStatus status = ProcUIProcessMessages(TRUE);
        if (status == PROCUI_STATUS_EXITING) {
            break;
        }
        if (status == PROCUI_STATUS_RELEASE_FOREGROUND) {
            if (!away) {
                away = true;
                round++;
                note("HOME, round %d", round);
            }
            ProcUIDrawDoneRelease();
            continue;
        }
        if (status != PROCUI_STATUS_IN_FOREGROUND) {
            continue;
        }
        if (away) {
            away = false;
            note("--- foreground again");
            if (round == 1) {
                if (SDL_GetAtomicInt(&finished) == 1) {
#ifdef HOME_FAIL
                    verify_failure(&w);
#else
                    verify(&w);
#endif
                } else {
                    check(false, "the worker finished its work in the background");
                }
                note("round 1: %d failures", failures);
                /* round 2 only checks that closing with all of this queued works */
                if (SDL_GetAtomicInt(&finished) == 1) {
                    SDL_ReleaseGPUTexture(dev, w.b);
                    SDL_ReleaseGPUTexture(dev, w.mem1);
                    SDL_ReleaseGPUTransferBuffer(dev, w.down);
                    SDL_ReleaseGPUTransferBuffer(dev, w.again);
                    SDL_ReleaseGPUBuffer(dev, w.green);
                    SDL_ReleaseGPUBuffer(dev, w.red);
                    SDL_ReleaseGPUGraphicsPipeline(dev, w.pipe);
                }
                SDL_SetHint("SDL_GPU_GX2_RT_MEMORY", "mem2");
            }
        }
        if (frames++ == 0) {
            note("first frame");
        }
        SDL_PumpEvents();
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
        SDL_GPUTexture *swap = NULL;
        if (cb && SDL_WaitAndAcquireGPUSwapchainTexture(cb, win, &swap, NULL, NULL) && swap) {
            const float g = round == 0 ? 0.4f : failures ? 0.0f : 0.7f;
            const float r = round == 0 ? 0.4f : failures ? 0.8f : 0.0f;
            SDL_EndGPURenderPass(begin(cb, swap, SDL_GPU_LOADOP_CLEAR, r, g, round == 0 ? 0.4f : 0.0f, NULL));
        }
        if (cb) {
            SDL_EndGPURenderPass(begin(cb, w.stays, SDL_GPU_LOADOP_CLEAR, 0, 0, 1, NULL));
            SDL_SubmitGPUCommandBuffer(cb);
        }
    }

    note("exiting (round %d, worker finished round %d)", round, SDL_GetAtomicInt(&finished));
    SDL_SetAtomicInt(&stop, 1);
#ifdef HOME_PROBE
    OSJoinThread(&probe_thread, NULL);
#else
    SDL_WaitThread(thread, NULL);
#endif
    ProcUIShutdown();
    if (w.fence && round == 2) {
        SDL_ReleaseGPUFence(dev, w.fence);
    }
    SDL_ReleaseGPUTexture(dev, w.stays);
    SDL_DestroyGPUDevice(dev);
    note("device destroyed");
    SDL_Quit();
    note("done, %d failures", failures);
    return 0;
}
