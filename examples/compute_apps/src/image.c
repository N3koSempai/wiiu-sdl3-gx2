/* Copyright (c) 2026 n3kosempai
 * SPDX-License-Identifier: Zlib
 *
 * Compute writes storage textures: formats, a partial write that keeps the rest, a mip level, an array layer and `cycle`, each
 * read back and compared. Then an animated plasma computed every frame. GREEN background: all checks pass; RED: something failed.
 * Log: sd:/compute_image.txt. HOME quits. */
#include "common.h"
#include "img_rgba8_cs.h"
#include "img_half_cs.h"
#include "img_r32f_cs.h"
#include "img_rgba32f_cs.h"
#include "img_rgba16f_cs.h"
#include "plasma_cs.h"

static int failures;
static SDL_GPUComputePipeline *plasma;
static SDL_GPUTexture *screen_tex;
static float now;

static SDL_GPUTexture *texture(SDL_GPUTextureFormat fmt, Uint32 size, Uint32 levels, Uint32 layers)
{
    SDL_GPUTextureCreateInfo ti = { .type = layers > 1 ? SDL_GPU_TEXTURETYPE_2D_ARRAY : SDL_GPU_TEXTURETYPE_2D, .format = fmt,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE, .width = size, .height = size,
        .layer_count_or_depth = layers, .num_levels = levels, .sample_count = SDL_GPU_SAMPLECOUNT_1 };
    SDL_GPUTexture *t = SDL_CreateGPUTexture(dev, &ti);
    if (!t) die("texture");
    return t;
}

static void write_image(SDL_GPUCommandBuffer *cb, SDL_GPUComputePipeline *p, SDL_GPUTexture *t, Uint32 mip, Uint32 layer, Uint32 size, bool cycle)
{
    SDL_GPUStorageTextureReadWriteBinding bind = { .texture = t, .mip_level = mip, .layer = layer, .cycle = cycle };
    SDL_GPUComputePass *cp = SDL_BeginGPUComputePass(cb, &bind, 1, NULL, 0);
    SDL_BindGPUComputePipeline(cp, p);
    SDL_DispatchGPUCompute(cp, (size + 7) / 8, (size + 7) / 8, 1);
    SDL_EndGPUComputePass(cp);
}

static void *download(SDL_GPUTexture *t, Uint32 mip, Uint32 layer, Uint32 size, Uint32 bpp)
{
    SDL_GPUTransferBuffer *tb = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, size * size * bpp);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTextureRegion src = { .texture = t, .mip_level = mip, .layer = layer, .w = size, .h = size, .d = 1 };
    SDL_GPUTextureTransferInfo dst = { .transfer_buffer = tb };
    SDL_DownloadFromGPUTexture(cp, &src, &dst);
    SDL_EndGPUCopyPass(cp);
    submit_wait(cb);
    void *out = SDL_malloc(size * size * bpp);
    SDL_memcpy(out, SDL_MapGPUTransferBuffer(dev, tb, false), size * size * bpp);
    SDL_UnmapGPUTransferBuffer(dev, tb);
    SDL_ReleaseGPUTransferBuffer(dev, tb);
    return out;
}

static void upload(SDL_GPUTexture *t, Uint32 size, const void *data)
{
    SDL_GPUTransferBuffer *tb = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, size * size * 4);
    SDL_memcpy(SDL_MapGPUTransferBuffer(dev, tb, false), data, size * size * 4);
    SDL_UnmapGPUTransferBuffer(dev, tb);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTextureTransferInfo src = { .transfer_buffer = tb };
    SDL_GPUTextureRegion dst = { .texture = t, .w = size, .h = size, .d = 1 };
    SDL_UploadToGPUTexture(cp, &src, &dst, false);
    SDL_EndGPUCopyPass(cp);
    submit_wait(cb);
    SDL_ReleaseGPUTransferBuffer(dev, tb);
}

static void report(const char *what, Uint32 good, Uint32 total, Uint32 first_read)
{
    say("%s: %u of %u right%s", what, (unsigned)good, (unsigned)total, good == total ? "" : " FAIL");
    if (good != total) {
        say("  first wrong word read: %08x", (unsigned)first_read);
        failures++;
    }
}

static Uint32 rgba8_word(Uint32 x, Uint32 y) { return ((x & 255u) << 24) | ((y & 255u) << 16) | (((x + y) & 255u) << 8) | 255u; }

static void check_rgba8(const char *what, SDL_GPUComputePipeline *p, Uint32 size, Uint32 levels, Uint32 layers, Uint32 mip, Uint32 layer, bool cycle)
{
    SDL_GPUTexture *t = texture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, size, levels, layers);
    const Uint32 s = size >> mip;
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    write_image(cb, p, t, mip, layer, s, cycle);
    submit_wait(cb);
    Uint32 *v = download(t, mip, layer, s, 4);   /* bytes R,G,B,A: a big-endian word 0xRRGGBBAA */
    Uint32 good = 0, bad = 0;
    for (Uint32 y = 0; y < s; y++)
        for (Uint32 x = 0; x < s; x++)
            if (v[y * s + x] == rgba8_word(x, y)) good++;
            else bad = v[y * s + x];
    report(what, good, s * s, bad);
    SDL_free(v);
    SDL_ReleaseGPUTexture(dev, t);
}

static void check_partial(SDL_GPUComputePipeline *half)
{
    static Uint32 old[64 * 64];
    for (Uint32 i = 0; i < 64 * 64; i++) old[i] = 0x10203040u + i;
    SDL_GPUTexture *t = texture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 64, 1, 1);
    upload(t, 64, old);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    write_image(cb, half, t, 0, 0, 64, false);
    submit_wait(cb);
    Uint32 *v = download(t, 0, 0, 64, 4);
    Uint32 good = 0, bad = 0;
    for (Uint32 i = 0; i < 64 * 64; i++)
        if (v[i] == (i % 64 < 32 ? 0xff00ffffu : old[i])) good++;
        else bad = v[i];
    report("partial write keeps the other half", good, 64 * 64, bad);
    SDL_free(v);
    SDL_ReleaseGPUTexture(dev, t);
}

static void check_float(SDL_GPUComputePipeline *p, SDL_GPUTextureFormat fmt, Uint32 channels, const char *what)
{
    SDL_GPUTexture *t = texture(fmt, 64, 1, 1);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    write_image(cb, p, t, 0, 0, 64, false);
    submit_wait(cb);
    float *v = download(t, 0, 0, 64, channels * 4);
    Uint32 good = 0, bad = 0;
    for (Uint32 y = 0; y < 64; y++) {
        for (Uint32 x = 0; x < 64; x++) {
            const float *c = v + (y * 64 + x) * channels;
            const bool ok = channels == 1 ? c[0] == (float)(x + y * 256) + 0.5f
                                          : c[0] == (float)x && c[1] == (float)y && c[2] == (float)(x * y) && c[3] == -1.5f;
            if (ok) good++;
            else SDL_memcpy(&bad, c, 4);
        }
    }
    report(what, good, 64 * 64, bad);
    SDL_free(v);
    SDL_ReleaseGPUTexture(dev, t);
}

static Uint16 half(float f)   /* exact for the small multiples of 1/4 used here */
{
    Uint32 u;
    SDL_memcpy(&u, &f, 4);
    if (!(u << 1)) return (Uint16)(u >> 16);
    return (Uint16)(((u >> 16) & 0x8000u) | ((((u >> 23) & 0xffu) - 112u) << 10) | ((u >> 13) & 0x3ffu));
}

static void check_half(SDL_GPUComputePipeline *p)
{
    SDL_GPUTexture *t = texture(SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, 64, 1, 1);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    write_image(cb, p, t, 0, 0, 64, false);
    submit_wait(cb);
    Uint16 *v = download(t, 0, 0, 64, 8);
    Uint32 good = 0, bad = 0;
    for (Uint32 y = 0; y < 64; y++) {
        for (Uint32 x = 0; x < 64; x++) {
            const Uint16 *c = v + (y * 64 + x) * 4;
            if (c[0] == half((float)x / 4) && c[1] == half((float)y / 4) && c[2] == half(-0.5f) && c[3] == half(1.0f)) good++;
            else bad = ((Uint32)c[0] << 16) | c[1];
        }
    }
    report("RGBA16F", good, 64 * 64, bad);
    SDL_free(v);
    SDL_ReleaseGPUTexture(dev, t);
}

static void plasma_frame(SDL_GPUCommandBuffer *cb)
{
    const float u[4] = { now, 0, 0, 0 };
    now += 0.03f;
    SDL_PushGPUComputeUniformData(cb, 0, u, sizeof(u));
    write_image(cb, plasma, screen_tex, 0, 0, 256, true);
}

#define IMG(n, nubo) compute_pipe(n##_cs, sizeof(n##_cs), 0, 1, 0, nubo, 8, 8)

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    app_init("compute_image");
    SDL_GPUComputePipeline *rgba8 = IMG(img_rgba8, 0), *halfp = IMG(img_half, 0), *r32f = IMG(img_r32f, 0),
                           *rgba32f = IMG(img_rgba32f, 0), *rgba16f = IMG(img_rgba16f, 0);
    plasma = IMG(plasma, 1);
    show_color(BLUE);
    check_rgba8("RGBA8 256x256", rgba8, 256, 1, 1, 0, 0, false);
    check_rgba8("RGBA8 with cycle", rgba8, 64, 1, 1, 0, 0, true);
    check_rgba8("RGBA8 mip level 1", rgba8, 128, 2, 1, 1, 0, false);
    check_rgba8("RGBA8 array layer 2", rgba8, 64, 1, 3, 0, 2, false);
    check_partial(halfp);
    check_float(r32f, SDL_GPU_TEXTUREFORMAT_R32_FLOAT, 1, "R32F");
    check_float(rgba32f, SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT, 4, "RGBA32F");
    check_half(rgba16f);
    say("=== %s (%d checks failed)", failures ? "FAIL" : "PASS", failures);
    screen_tex = texture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 256, 1, 1);
    show_until_home(failures ? RED : GREEN, screen_tex, 256, 256, plasma_frame);
    SDL_Quit();
    return 0;
}
