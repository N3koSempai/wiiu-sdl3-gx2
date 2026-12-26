/* Copyright (c) 2026 n3kosempai
 * SPDX-License-Identifier: Zlib
 *
 * compute_bench: milliseconds per frame with several compute dispatches. Each scenario does N independent dispatches of 4096
 * invocations, each with its own compute pass and buffer ("split"), or the same work as one dispatch ("merged"): the difference
 * is what the per-dispatch overhead and serialization of the driver cost. Every buffer is verified after its scenario.
 * Built with -DBENCH_OLD=ON against a driver with the sync hint, it measures that driver with "cpu" and "wait".
 * The screens are dark while it measures, then GREEN (all results right) or RED. Log: sd:/compute_bench[_old].txt. HOME quits. */
#include "common.h"
#include "stress_cs.h"

#define PER       4096u   /* words, and invocations, of one dispatch of the split case */
#define MAX_N     64u
#define ITERS     256u
#define WARMUP    30
#define FRAMES    200

#ifdef BENCH_OLD
static const char *const modes[] = { "cpu", "wait" };
#define LOG_NAME "compute_bench_old"
#else
static const char *const modes[] = { "new" };
#define LOG_NAME "compute_bench"
#endif

static SDL_GPUComputePipeline *kernel;
static SDL_GPUBuffer *bufs[MAX_N], *merged_buf;
static SDL_GPUTransferBuffer *down;

static void dispatch(SDL_GPUCommandBuffer *cb, SDL_GPUBuffer *out, Uint32 seed, Uint32 groups)
{
    const Uint32 params[4] = { seed, ITERS, 1, 0 };
    SDL_PushGPUComputeUniformData(cb, 0, params, sizeof(params));
    SDL_GPUStorageBufferReadWriteBinding bind = { .buffer = out, .cycle = true };
    SDL_GPUComputePass *cp = SDL_BeginGPUComputePass(cb, NULL, 0, &bind, 1);
    SDL_BindGPUComputePipeline(cp, kernel);
    SDL_DispatchGPUCompute(cp, groups, 1, 1);
    SDL_EndGPUComputePass(cp);
}

/* One frame: the compute work and a clear of the screen. Returns the time the CPU spent recording the compute passes. */
static Uint64 frame(Uint32 n, bool merged, Uint32 seed)
{
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GPUTexture *swap = NULL;
    SDL_WaitAndAcquireGPUSwapchainTexture(cb, win, &swap, NULL, NULL);
    const Uint64 t0 = SDL_GetTicksNS();
    if (merged) {
        if (n) dispatch(cb, merged_buf, seed, n * (PER / 64u));
    } else {
        for (Uint32 i = 0; i < n; i++) dispatch(cb, bufs[i], seed + i * PER, PER / 64u);
    }
    const Uint64 spent = SDL_GetTicksNS() - t0;
    if (swap) {
        SDL_GPUColorTargetInfo ct = { .texture = swap, .clear_color = { 0.05f, 0.05f, 0.25f, 1.0f },
                                      .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_STORE };
        SDL_EndGPURenderPass(SDL_BeginGPURenderPass(cb, &ct, 1, NULL));
    }
    SDL_SubmitGPUCommandBuffer(cb);
    return spent;
}

/* Words of `b` that are not the kernel's result for seed, seed + 1, ... */
static Uint32 wrong_words(SDL_GPUBuffer *b, Uint32 words, Uint32 seed)
{
    static Uint32 mul, add;
    if (!mul) {
        mul = 1;
        for (Uint32 i = 0; i < ITERS; i++) {
            mul *= 1664525u;
            add = add * 1664525u + 1013904223u;
        }
    }
    copy_buffer_data(b, down, words * 4u, false);
    const Uint32 *v = SDL_MapGPUTransferBuffer(dev, down, false);
    Uint32 wrong = 0;
    for (Uint32 i = 0; i < words; i++) wrong += v[i] != (i + seed) * mul + add;
    SDL_UnmapGPUTransferBuffer(dev, down);
    return wrong;
}

static Uint32 scenario(const char *mode, Uint32 n, bool merged)
{
    Uint64 t0 = 0, cpu = 0;
    Uint32 seed = 0;
    for (int f = 0; f < WARMUP + FRAMES; f++) {
        if (!app_alive()) return 0;
        if (f == WARMUP) t0 = SDL_GetTicksNS();
        seed = 1000u + (Uint32)f;
        const Uint64 spent = frame(n, merged, seed);
        if (f >= WARMUP) cpu += spent;
    }
    SDL_WaitForGPUIdle(dev);
    const double ms = (double)(SDL_GetTicksNS() - t0) / 1e6 / FRAMES;
    Uint32 wrong = 0;
    if (merged && n) wrong = wrong_words(merged_buf, n * PER, seed);
    else for (Uint32 i = 0; i < n; i++) wrong += wrong_words(bufs[i], PER, seed + i * PER);
    say("%s, %2u dispatches, %s: %6.2f ms per frame, %6.2f ms of CPU recording compute, %u wrong words", mode, (unsigned)n,
        merged ? "merged" : "split ", ms, (double)cpu / 1e6 / FRAMES, (unsigned)wrong);
    return wrong;
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    app_init(LOG_NAME);
    SDL_SetGPUSwapchainParameters(dev, win, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_IMMEDIATE);
    kernel = compute_pipe(stress_cs, sizeof(stress_cs), 0, 0, 1, 1, 64, 1);
    const SDL_GPUBufferUsageFlags use = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ;
    for (Uint32 i = 0; i < MAX_N; i++) bufs[i] = buffer(use, PER * 4u);
    merged_buf = buffer(use, MAX_N * PER * 4u);
    down = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, MAX_N * PER * 4u);

    Uint32 wrong = 0;
    for (Uint32 m = 0; m < SDL_arraysize(modes); m++) {
#ifdef BENCH_OLD
        SDL_SetHint("SDL_GPU_GX2_COMPUTE_SYNC", modes[m]);
#endif
        wrong += scenario(modes[m], 0, false);
        static const Uint32 counts[] = { 1, 4, 16, 64 };
        for (Uint32 c = 0; c < SDL_arraysize(counts); c++) {
            wrong += scenario(modes[m], counts[c], false);
            if (counts[c] > 1) wrong += scenario(modes[m], counts[c], true);
        }
    }
    say("=== done, %u wrong words. HOME quits.", (unsigned)wrong);
    show_until_home(wrong ? RED : GREEN, NULL, 0, 0, NULL);
    SDL_Quit();
    return 0;
}
