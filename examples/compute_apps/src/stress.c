/* Copyright (c) 2026 n3kosempai
 * SPDX-License-Identifier: Zlib
 *
 * Does the fast compute sync (hint SDL_GPU_GX2_COMPUTE_SYNC = "wait") really wait? Long kernels over 2 MiB, so that copying
 * their output too early gives wrong words. Modes: the default (CPU waits), "wait", "none" (no waiting, the export cache is
 * still flushed) and "unsafe" (neither), which is the control: it must FAIL, or the test proves nothing.
 * GREEN: wait is right and the control fails. YELLOW: wait is right but the control passes too. RED: the default or wait fails.
 * Log: sd:/compute_stress.txt. HOME quits. */
#include "common.h"
#include "stress_cs.h"
#include "addone_cs.h"

#define WORDS  (512u * 1024u)
#define ITERS  256u
#define ROUNDS 8

static SDL_GPUComputePipeline *stress, *addone;
static SDL_GPUBuffer *a, *b;
static SDL_GPUTransferBuffer *up, *down;
static Uint32 mul_k, add_k;   /* ITERS steps of x -> x * m + c, composed */

static Uint32 kernel(Uint32 n, Uint32 seed) { return mul_k * (n + seed) + add_k; }

static void dispatch(SDL_GPUCommandBuffer *cb, SDL_GPUBuffer *out, Uint32 seed, Uint32 stride)
{
    const Uint32 u[4] = { seed, ITERS, stride, 0 };
    SDL_PushGPUComputeUniformData(cb, 0, u, sizeof(u));
    SDL_GPUStorageBufferReadWriteBinding bind = { .buffer = out };
    SDL_GPUComputePass *cp = SDL_BeginGPUComputePass(cb, NULL, 0, &bind, 1);
    SDL_BindGPUComputePipeline(cp, stress);
    SDL_DispatchGPUCompute(cp, WORDS / stride / 64u, 1, 1);
    SDL_EndGPUComputePass(cp);
}

static const Uint32 *read_back(SDL_GPUBuffer *buf)
{
    copy_buffer_data(buf, down, WORDS * 4u, false);
    return SDL_MapGPUTransferBuffer(dev, down, false);
}

/* Number of wrong words. kind: 0 write all, 1 write the even words of a buffer the CPU filled, 2 a second kernel reads it. */
static Uint32 run(int kind, Uint32 seed)
{
    if (kind == 1) {
        Uint32 *m = SDL_MapGPUTransferBuffer(dev, up, false);
        for (Uint32 i = 0; i < WORDS; i++) m[i] = seed ^ i;
        SDL_UnmapGPUTransferBuffer(dev, up);
        copy_buffer_data(a, up, WORDS * 4u, true);
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    dispatch(cb, a, seed, kind == 1 ? 2 : 1);
    if (kind == 2) {
        SDL_GPUStorageBufferReadWriteBinding bind = { .buffer = b };
        SDL_GPUComputePass *cp = SDL_BeginGPUComputePass(cb, NULL, 0, &bind, 1);
        SDL_BindGPUComputePipeline(cp, addone);
        SDL_BindGPUComputeStorageBuffers(cp, 0, &a, 1);
        SDL_DispatchGPUCompute(cp, WORDS / 64u, 1, 1);
        SDL_EndGPUComputePass(cp);
    }
    submit_wait(cb);
    const Uint32 *v = read_back(kind == 2 ? b : a);
    Uint32 wrong = 0;
    for (Uint32 i = 0; i < WORDS; i++) {
        Uint32 want = kind == 0 ? kernel(i, seed) : kind == 2 ? kernel(i, seed) + 1u : i % 2 ? seed ^ i : kernel(i / 2, seed);
        wrong += v[i] != want;
    }
    SDL_UnmapGPUTransferBuffer(dev, down);
    return wrong;
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    app_init("compute_stress");
    stress = compute_pipe(stress_cs, sizeof(stress_cs), 0, 0, 1, 1, 64, 1);
    addone = compute_pipe(addone_cs, sizeof(addone_cs), 1, 0, 1, 0, 64, 1);
    const SDL_GPUBufferUsageFlags use = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE;
    a = buffer(use, WORDS * 4u);
    b = buffer(use, WORDS * 4u);
    up = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, WORDS * 4u);
    down = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, WORDS * 4u);
    mul_k = 1; add_k = 0;
    for (Uint32 i = 0; i < ITERS; i++) {
        mul_k *= 1664525u;
        add_k = add_k * 1664525u + 1013904223u;
    }

    /* how long one of the long dispatches takes, without reading anything back */
    for (int r = 0; r < 3; r++) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
        dispatch(cb, a, (Uint32)r, 1);
        const Uint64 t0 = SDL_GetTicksNS();
        submit_wait(cb);
        say("one dispatch with its copy: %.1f ms", (double)(SDL_GetTicksNS() - t0) / 1e6);
    }

    static const char *const modes[4] = { "cpu", "wait", "none", "unsafe" };
    static const char *const kinds[3] = { "write all", "partial write", "chain" };
    Uint32 total[4] = { 0, 0, 0, 0 };
    for (int m = 0; m < 4 && app_alive(); m++) {
        SDL_SetHint("SDL_GPU_GX2_COMPUTE_SYNC", modes[m]);
        for (int k = 0; k < 3; k++) {
            Uint32 wrong = 0;
            const Uint64 t0 = SDL_GetTicksNS();
            show_color(BLUE);
            say("mode %s, %s: running", modes[m], kinds[k]);
            for (int r = 0; r < ROUNDS; r++) wrong += run(k, (Uint32)(1000 * m + 100 * k + r));
            say("mode %s, %s: %u wrong words in %d rounds, %.1f ms per round (with readback)", modes[m], kinds[k], (unsigned)wrong,
                ROUNDS, (double)(SDL_GetTicksNS() - t0) / 1e6 / ROUNDS);
            total[m] += wrong;
        }
    }
    const bool good = !total[0] && !total[1];
    say("=== %s", !good ? "FAIL: the default or the wait mode gave wrong words"
                  : total[3] ? "PASS: wait is right and the control without sync fails"
                             : "INCONCLUSIVE: the control without sync passed too");
    show_until_home(!good ? RED : total[3] ? GREEN : YELLOW, NULL, 0, 0, NULL);
    SDL_Quit();
    return 0;
}
