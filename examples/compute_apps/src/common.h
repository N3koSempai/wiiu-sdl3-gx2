/* Copyright (c) 2026 n3kosempai
 * SPDX-License-Identifier: Zlib
 *
 * Shared by the compute apps: device, window, log to sd:/<app>.txt (flushed per line, so a hang keeps it) and buffer helpers. */
#pragma once
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#define BLUE   ((SDL_FColor){ 0.0f, 0.1f, 0.5f, 1.0f })
#define GREEN  ((SDL_FColor){ 0.0f, 0.5f, 0.1f, 1.0f })
#define RED    ((SDL_FColor){ 0.6f, 0.0f, 0.0f, 1.0f })
#define YELLOW ((SDL_FColor){ 0.7f, 0.6f, 0.0f, 1.0f })

static SDL_GPUDevice *dev;
static SDL_Window *win;
static char log_path[128];
static bool quit_asked;

static void say(const char *fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    SDL_Log("%s", line);
    FILE *f = fopen(log_path, "a");
    if (f) {
        fprintf(f, "%s\n", line);
        fclose(f);
    }
}

static SDL_AssertState SDLCALL on_assert(const SDL_AssertData *data, void *userdata)
{
    (void)userdata;
    say("SDL ASSERT: %s (%s:%d)", data->condition, data->filename, data->linenum);
    return SDL_ASSERTION_IGNORE;
}

static void die(const char *what)
{
    say("FAILED: %s: %s", what, SDL_GetError());
    exit(1);
}

static void app_init(const char *name)
{
    snprintf(log_path, sizeof(log_path), "fs:/vol/external01/%s.txt", name);
    remove(log_path);
    SDL_SetAssertionHandler(on_assert, NULL);
#ifdef CEMU
    SDL_SetHint("SDL_GPU_GX2_UBO_INVALIDATE", "perpush");
#endif
    if (!SDL_Init(SDL_INIT_VIDEO)) die("SDL_Init");
    dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_PRIVATE, true, "gx2");
    win = SDL_CreateWindow(name, 1280, 720, 0);
    if (!dev || !win || !SDL_ClaimWindowForGPUDevice(dev, win)) die("device");
}

/* false once the console asks to quit (HOME). */
static bool app_alive(void)
{
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_EVENT_QUIT) quit_asked = true;
    }
    return !quit_asked;
}

__attribute__((unused)) static SDL_GPUComputePipeline *compute_pipe(const unsigned char *code, size_t len, Uint32 nro, Uint32 nrwt, Uint32 nrw, Uint32 nubo,
                                            Uint32 tx, Uint32 ty)
{
    SDL_GPUComputePipelineCreateInfo ci = { .code = code, .code_size = len, .entrypoint = "main",
        .format = SDL_GPU_SHADERFORMAT_PRIVATE, .num_readonly_storage_buffers = nro, .num_readwrite_storage_textures = nrwt,
        .num_readwrite_storage_buffers = nrw, .num_uniform_buffers = nubo, .threadcount_x = tx, .threadcount_y = ty, .threadcount_z = 1 };
    SDL_GPUComputePipeline *p = SDL_CreateGPUComputePipeline(dev, &ci);
    if (!p) die("compute pipeline");
    return p;
}

__attribute__((unused)) static SDL_GPUBuffer *buffer(SDL_GPUBufferUsageFlags usage, Uint32 size)
{
    SDL_GPUBufferCreateInfo bi = { .usage = usage, .size = size };
    SDL_GPUBuffer *b = SDL_CreateGPUBuffer(dev, &bi);
    if (!b) die("buffer");
    return b;
}

static SDL_GPUTransferBuffer *transfer(SDL_GPUTransferBufferUsage usage, Uint32 size)
{
    SDL_GPUTransferBufferCreateInfo ti = { .usage = usage, .size = size };
    SDL_GPUTransferBuffer *t = SDL_CreateGPUTransferBuffer(dev, &ti);
    if (!t) die("transfer buffer");
    return t;
}

static void submit_wait(SDL_GPUCommandBuffer *cb)
{
    SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
    if (!f) die("submit");
    SDL_WaitForGPUFences(dev, true, &f, 1);
    SDL_ReleaseGPUFence(dev, f);
}

__attribute__((unused)) static void copy_buffer_data(SDL_GPUBuffer *b, SDL_GPUTransferBuffer *t, Uint32 size, bool upload)
{
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUBufferRegion r = { b, 0, size };
    SDL_GPUTransferBufferLocation l = { t, 0 };
    if (upload) SDL_UploadToGPUBuffer(cp, &l, &r, false);
    else SDL_DownloadFromGPUBuffer(cp, &r, &l);
    SDL_EndGPUCopyPass(cp);
    submit_wait(cb);
}

/* A few frames in one color: "working", before something that takes a while without presenting. */
__attribute__((unused)) static void show_color(SDL_FColor color)
{
    for (int i = 0; i < 3 && app_alive(); i++) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
        SDL_GPUTexture *swap = NULL;
        SDL_WaitAndAcquireGPUSwapchainTexture(cb, win, &swap, NULL, NULL);
        if (swap) {
            SDL_GPUColorTargetInfo ct = { .texture = swap, .clear_color = color, .load_op = SDL_GPU_LOADOP_CLEAR,
                                          .store_op = SDL_GPU_STOREOP_STORE };
            SDL_EndGPURenderPass(SDL_BeginGPURenderPass(cb, &ct, 1, NULL));
        }
        SDL_SubmitGPUCommandBuffer(cb);
    }
}

/* The whole screen in one color, until HOME. */
__attribute__((unused)) static void show_until_home(SDL_FColor color, SDL_GPUTexture *image, Uint32 iw, Uint32 ih, void (*frame)(SDL_GPUCommandBuffer *))
{
    while (app_alive()) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
        SDL_GPUTexture *swap = NULL;
        Uint32 w = 0, h = 0;
        SDL_WaitAndAcquireGPUSwapchainTexture(cb, win, &swap, &w, &h);
        if (frame) frame(cb);
        if (swap) {
            SDL_GPUColorTargetInfo ct = { .texture = swap, .clear_color = color, .load_op = SDL_GPU_LOADOP_CLEAR,
                                          .store_op = SDL_GPU_STOREOP_STORE };
            SDL_EndGPURenderPass(SDL_BeginGPURenderPass(cb, &ct, 1, NULL));
            if (image) {
                SDL_GPUBlitInfo bi = { .source = { image, 0, 0, 0, 0, iw, ih }, .destination = { swap, 0, 0, (w - 512) / 2, (h - 512) / 2, 512, 512 },
                                       .load_op = SDL_GPU_LOADOP_LOAD, .filter = SDL_GPU_FILTER_NEAREST };
                SDL_BlitGPUTexture(cb, &bi);
            }
        }
        SDL_SubmitGPUCommandBuffer(cb);
    }
}

