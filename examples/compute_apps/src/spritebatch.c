/* Copyright (c) 2026 n3kosempai
 * SPDX-License-Identifier: Zlib
 *
 * A compute sprite batch: the CPU uploads one record per sprite, a kernel builds 6 vertices per sprite (1.3 MiB) and they are
 * drawn. It times 300 frames without vsync with the default compute sync and 300 with "wait", checks the vertices, and then
 * keeps animating with "wait". You should see thousands of small colored squares spinning and drifting: the background is dark
 * red while it measures and dark blue when it has finished. It starts by checking reads of one, two and four words.
 * Log: sd:/compute_sprites.txt. HOME quits. */
#include "common.h"
#include "sprites_cs.h"
#include "col_gsh.h"
#include "load1_cs.h"
#include "load2_cs.h"
#include "load4_cs.h"

#define SPRITES 8192u
#define VERTS   (SPRITES * 6u)
#define FRAMES  300

typedef struct { float x, y, angle, size, r, g, b, pad; } Sprite;

static SDL_GPUComputePipeline *build;
static SDL_GPUGraphicsPipeline *draw;
static SDL_GPUBuffer *sprites, *vertices;
static SDL_GPUTransferBuffer *up;
static Uint32 tick;
static SDL_FColor background = { 0.25f, 0.02f, 0.02f, 1.0f };

/* A kernel copies a buffer of `words` words reading `width` at a time, up to the very last one. */
static void check_load(const unsigned char *code, size_t len, Uint32 width, Uint32 words)
{
    SDL_GPUComputePipeline *p = compute_pipe(code, len, 1, 0, 1, 0, 64, 1);
    SDL_GPUBuffer *in = buffer(SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ, words * 4u);
    SDL_GPUBuffer *out = buffer(SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE, words * 4u);
    SDL_GPUTransferBuffer *tu = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, words * 4u);
    SDL_GPUTransferBuffer *td = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, words * 4u);
    Uint32 *m = SDL_MapGPUTransferBuffer(dev, tu, false);
    for (Uint32 i = 0; i < words; i++) m[i] = 0x5A010200u + i;
    SDL_UnmapGPUTransferBuffer(dev, tu);
    copy_buffer_data(in, tu, words * 4u, true);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GPUStorageBufferReadWriteBinding bind = { .buffer = out };
    SDL_GPUComputePass *cp = SDL_BeginGPUComputePass(cb, NULL, 0, &bind, 1);
    SDL_BindGPUComputePipeline(cp, p);
    SDL_BindGPUComputeStorageBuffers(cp, 0, &in, 1);
    SDL_DispatchGPUCompute(cp, (words / width + 63u) / 64u, 1, 1);
    SDL_EndGPUComputePass(cp);
    submit_wait(cb);
    copy_buffer_data(out, td, words * 4u, false);
    const Uint32 *v = SDL_MapGPUTransferBuffer(dev, td, false);
    Uint32 good = 0, first = words;
    for (Uint32 i = 0; i < words; i++) {
        if (v[i] == 0x5A010200u + i) good++;
        else if (first == words) first = i;
    }
    say("reads of %u word(s): %u of %u right", (unsigned)width, (unsigned)good, (unsigned)words);
    if (first < words) say("  first wrong at %u: %08x", (unsigned)first, (unsigned)v[first]);
    SDL_UnmapGPUTransferBuffer(dev, td);
    SDL_ReleaseGPUTransferBuffer(dev, tu);
    SDL_ReleaseGPUTransferBuffer(dev, td);
    SDL_ReleaseGPUBuffer(dev, in);
    SDL_ReleaseGPUBuffer(dev, out);
    SDL_ReleaseGPUComputePipeline(dev, p);
}

static void fill(Sprite *s, Uint32 i, float t)
{
    const float u = (float)(i % 128u), v = (float)(i / 128u);
    s->x = -0.97f + u * (1.94f / 127.0f) + 0.01f * SDL_sinf(t + v);
    s->y = -0.95f + v * (1.90f / 63.0f) + 0.02f * SDL_sinf(t * 1.7f + u * 0.2f);
    s->angle = t + (float)i * 0.01f;
    s->size = 0.011f;
    s->r = 0.5f + 0.5f * SDL_sinf(u * 0.05f + t);
    s->g = 0.5f + 0.5f * SDL_sinf(v * 0.1f);
    s->b = 1.0f - s->r * 0.5f;
    s->pad = 0.0f;
}

static void frame(SDL_GPUCommandBuffer *cb, SDL_GPUTexture *swap)
{
    Sprite *m = SDL_MapGPUTransferBuffer(dev, up, true);
    for (Uint32 i = 0; i < SPRITES; i++) fill(&m[i], i, (float)tick / 60.0f);
    SDL_UnmapGPUTransferBuffer(dev, up);
    tick++;
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTransferBufferLocation src = { up, 0 };
    SDL_GPUBufferRegion dst = { sprites, 0, SPRITES * sizeof(Sprite) };
    SDL_UploadToGPUBuffer(copy, &src, &dst, true);
    SDL_EndGPUCopyPass(copy);

    SDL_GPUStorageBufferReadWriteBinding bind = { .buffer = vertices, .cycle = true };
    SDL_GPUComputePass *cp = SDL_BeginGPUComputePass(cb, NULL, 0, &bind, 1);
    SDL_BindGPUComputePipeline(cp, build);
    SDL_BindGPUComputeStorageBuffers(cp, 0, &sprites, 1);
    SDL_DispatchGPUCompute(cp, VERTS / 64u, 1, 1);
    SDL_EndGPUComputePass(cp);

    if (!swap) return;
    SDL_GPUColorTargetInfo ct = { .texture = swap, .clear_color = background, .load_op = SDL_GPU_LOADOP_CLEAR,
                                  .store_op = SDL_GPU_STOREOP_STORE };
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
    SDL_BindGPUGraphicsPipeline(rp, draw);
    SDL_GPUBufferBinding vb = { vertices, 0 };
    SDL_BindGPUVertexBuffers(rp, 0, &vb, 1);
    const float mvp[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }, tint[4] = { 1, 1, 1, 1 };
    SDL_PushGPUVertexUniformData(cb, 0, mvp, sizeof(mvp));
    SDL_PushGPUFragmentUniformData(cb, 0, tint, sizeof(tint));
    SDL_DrawGPUPrimitives(rp, VERTS, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
}

static void present_frame(void)
{
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GPUTexture *swap = NULL;
    SDL_WaitAndAcquireGPUSwapchainTexture(cb, win, &swap, NULL, NULL);
    frame(cb, swap);
    SDL_SubmitGPUCommandBuffer(cb);
}

/* The first corner of every sprite against the same maths on the CPU. */
static void check_vertices(const char *mode)
{
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    frame(cb, NULL);
    submit_wait(cb);
    const float t = (float)(tick - 1) / 60.0f;
    SDL_GPUTransferBuffer *down = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, VERTS * 28u);
    copy_buffer_data(vertices, down, VERTS * 28u, false);
    const float *v = SDL_MapGPUTransferBuffer(dev, down, false);
    Uint32 good = 0;
    for (Uint32 i = 0; i < SPRITES; i++) {
        Sprite s;
        fill(&s, i, t);
        const float c = -s.size, co = SDL_cosf(s.angle), si = SDL_sinf(s.angle);
        const float x = s.x + (c * co - c * si) * 0.5625f, y = s.y + c * si + c * co;
        const float *p = v + i * 42;
        good += SDL_fabsf(p[0] - x) < 0.002f && SDL_fabsf(p[1] - y) < 0.002f && SDL_fabsf(p[3] - s.r) < 0.001f;
    }
    for (Uint32 i = 0; i < SPRITES; i += SPRITES - 1u) {   /* the first and the last, as they came out */
        Sprite s;
        fill(&s, i, t);
        const float *p = v + i * 42;
        say("  sprite %u: in x %.3f y %.3f size %.3f r %.3f ; out %.3f %.3f %.3f rgb %.3f %.3f %.3f %.3f", (unsigned)i, s.x, s.y,
            s.size, s.r, p[0], p[1], p[2], p[3], p[4], p[5], p[6]);
    }
    SDL_UnmapGPUTransferBuffer(dev, down);
    SDL_ReleaseGPUTransferBuffer(dev, down);
    say("mode %s: %u of %u sprites with the right vertices", mode, (unsigned)good, SPRITES);
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    app_init("compute_sprites");
    build = compute_pipe(sprites_cs, sizeof(sprites_cs), 1, 0, 1, 0, 64, 1);
    SDL_GPUShaderCreateInfo si = { .code = col_gsh, .code_size = col_gsh_len, .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_PRIVATE,
                                   .stage = SDL_GPU_SHADERSTAGE_VERTEX, .num_uniform_buffers = 1 };
    SDL_GPUShader *vs = SDL_CreateGPUShader(dev, &si);
    si.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    SDL_GPUShader *fs = SDL_CreateGPUShader(dev, &si);
    SDL_GPUVertexBufferDescription vbd = { .slot = 0, .pitch = 28, .input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX };
    SDL_GPUVertexAttribute at[2] = { { 0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0 }, { 1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 12 } };
    SDL_GPUColorTargetDescription cd = { .format = SDL_GetGPUSwapchainTextureFormat(dev, win) };
    SDL_GPUGraphicsPipelineCreateInfo pi = { .vertex_shader = vs, .fragment_shader = fs, .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
        .vertex_input_state = { &vbd, 1, at, 2 }, .rasterizer_state = { .enable_depth_clip = true },
        .target_info = { .color_target_descriptions = &cd, .num_color_targets = 1 } };
    draw = SDL_CreateGPUGraphicsPipeline(dev, &pi);
    if (!vs || !fs || !draw) die("graphics pipeline");
    sprites = buffer(SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ, SPRITES * sizeof(Sprite));
    vertices = buffer(SDL_GPU_BUFFERUSAGE_VERTEX | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE, VERTS * 28u);
    up = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, SPRITES * sizeof(Sprite));

    check_load(load1_cs, sizeof(load1_cs), 1, 67);
    check_load(load2_cs, sizeof(load2_cs), 2, 66);
    check_load(load4_cs, sizeof(load4_cs), 4, 68);

    SDL_SetGPUSwapchainParameters(dev, win, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_IMMEDIATE);
    static const char *const modes[2] = { "cpu", "wait" };
    for (int m = 0; m < 2 && app_alive(); m++) {
        SDL_SetHint("SDL_GPU_GX2_COMPUTE_SYNC", modes[m]);
        check_vertices(modes[m]);
        for (int i = 0; i < 30 && app_alive(); i++) present_frame();   /* warm up */
        const Uint64 t0 = SDL_GetTicksNS();
        int n = 0;
        for (; n < FRAMES && app_alive(); n++) present_frame();
        SDL_WaitForGPUIdle(dev);
        say("mode %s: %.2f ms per frame over %d frames (%u sprites, no vsync)", modes[m], (double)(SDL_GetTicksNS() - t0) / 1e6 / (n ? n : 1), n, SPRITES);
    }
    SDL_SetGPUSwapchainParameters(dev, win, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_VSYNC);
    background = (SDL_FColor){ 0.02f, 0.02f, 0.2f, 1.0f };
    say("=== animating with wait; HOME quits");
    while (app_alive()) present_frame();
    SDL_Quit();
    return 0;
}
