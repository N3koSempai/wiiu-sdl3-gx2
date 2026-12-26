/* Copyright (c) 2026 n3kosempai
 * SPDX-License-Identifier: Zlib
 *
 * compute_fence: can the GPU wait for a compute dispatch with an end-of-pipe fence? See README.md.
 * Screens: blue while working, then GREEN / YELLOW / RED. Log: sd:/compute_fence.txt, written before each step. HOME quits. */
#include <coreinit/cache.h>
#include <coreinit/memorymap.h>
#include <coreinit/time.h>
#include <gx2/displaylist.h>
#include <gx2/draw.h>
#include <gx2/enum.h>
#include <gx2/event.h>
#include <gx2/mem.h>
#include <gx2/state.h>
#include <gx2/utils.h>
#include <whb/gfx.h>
#include <whb/log.h>
#include <whb/log_udp.h>
#include <whb/proc.h>
#include <whb/sdcard.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "compute_gsh.h"
#include "compute_gx2.h"
#include "lcg_gsh.h"

/* Exported by gx2.rpl (and libwut.a) but not declared by the wut headers. */
#define PIPE_TOP                0u
#define PIPE_BOTTOM_AFTER_FLUSH 2u
void GX2SubmitUserTimeStamp(uint64_t *out, uint64_t value, uint32_t pipeEvent, BOOL interrupt);
void GX2SetGPUFence(uint32_t *memory, uint32_t mask, GX2CompareFunction op, uint32_t value);

#define WORDS    (256u * 1024u)
#define BYTES    (WORDS * 4u) /* below the 2 MB limit of one CP_DMA */
#define ITERS    512u
#define ROUNDS   8
#define SENTINEL 0xDEADBEEFu

static char log_path[512];
static GX2ComputeShader *shader;
static uint32_t *export_buf, *copy_buf, *table;
static __attribute__((aligned(64))) uint32_t fence[16]; /* the first two words hold the 64-bit timestamp */
static int fence_word = -1; /* which of the two holds its low half: learned from the first timestamp that arrives */
static __attribute__((aligned(GX2_UNIFORM_BLOCK_ALIGNMENT))) uint32_t params[64];
static __attribute__((aligned(GX2_DISPATCH_PARAMS_ALIGNMENT))) GX2DispatchParams dispatch_params;
static uint32_t lcg_mul = 1, lcg_add = 0, sequence;

static void say(const char *fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    WHBLogPrintf("compute_fence: %s", line);
    FILE *f = log_path[0] ? fopen(log_path, "a") : NULL;
    if (f) {
        fprintf(f, "%s\n", line);
        fclose(f);
    }
}

static void show(float r, float g, float b)
{
    WHBGfxBeginRender();
    WHBGfxBeginRenderTV();
    WHBGfxClearColor(r, g, b, 1.0f);
    WHBGfxFinishRenderTV();
    WHBGfxBeginRenderDRC();
    WHBGfxClearColor(r, g, b, 1.0f);
    WHBGfxFinishRenderDRC();
    WHBGfxFinishRender();
}

static int load(void)
{
    CgshBlocks b;
    if (cgsh_find(lcg_gsh, sizeof(lcg_gsh), &b)) return -1;
    void *header = memalign(64, b.header_size);
    void *program = memalign(GX2_SHADER_PROGRAM_ALIGNMENT, b.program_size);
    if (!header || !program || cgsh_relocate(&b, header, (uint32_t)(uintptr_t)header)) return -1;
    memcpy(program, b.program, b.program_size);
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, program, b.program_size);
    shader = header;
    shader->program = program;
    shader->size = b.program_size;
    return 0;
}

/* Fills both buffers with the sentinel, enters compute mode and starts the long kernel. Does not wait. */
static void start(uint32_t seed)
{
    for (uint32_t i = 0; i < WORDS; i++) export_buf[i] = copy_buf[i] = SENTINEL;
    DCFlushRange(export_buf, BYTES);
    DCFlushRange(copy_buf, BYTES);
    params[0] = __builtin_bswap32(seed);
    params[1] = __builtin_bswap32(ITERS);
    params[2] = __builtin_bswap32(1u); /* stride */
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_UNIFORM_BLOCK, params, sizeof(params));
    dispatch_params.groupCountX = WORDS / 64u;
    dispatch_params.groupCountY = 1;
    dispatch_params.groupCountZ = 1;
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_TEXTURE, &dispatch_params, sizeof(dispatch_params));
    GX2SetShaderMode(GX2_SHADER_MODE_COMPUTE_SHADER);
    GX2SetShaderExportBuffer(export_buf, BYTES);
    GX2SetComputeShader(shader);
    GX2SetComputeUniformBlock(15, 512, table);
    GX2SetComputeUniformBlock(0, 16, params);
    GX2DispatchCompute(&dispatch_params);
}

static void leave_compute(GX2ContextState *ctx)
{
    GX2SetShaderExportBuffer(NULL, 0);
    GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
    GX2SetContextState(ctx);
}

/* Words that do not hold the final result. 'step' samples the buffer: the CPU must look before the GPU catches up. */
static uint32_t unfinished(const uint32_t *data, uint32_t seed, uint32_t step)
{
    uint32_t bad = 0;
    for (uint32_t i = step - 1u; i < WORDS; i += step) {
        bad += __builtin_bswap32(data[i]) != (i + seed) * lcg_mul + lcg_add;
    }
    return bad;
}

/* Zeroes the timestamp while the GPU is idle: the two kinds of event may lay it out differently. */
static void clear_fence(void)
{
    memset(fence, 0, sizeof(fence));
    DCFlushRange(fence, sizeof(fence));
}

/* The CPU waits, with a timeout, until the GPU has written the timestamp. */
static int arrived(uint32_t value)
{
    const OSTime limit = OSGetTime() + OSSecondsToTicks(2);
    do {
        DCInvalidateRange(fence, sizeof(fence));
        for (int i = 0; i < 2; i++) {
            if (fence[i] == value && fence[i ^ 1] == 0) {
                if (fence_word != i) say("  the low half of the timestamp is word %d", i);
                fence_word = i;
                return 1;
            }
        }
    } while (OSGetTime() < limit);
    say("  timestamp %u never arrived, memory holds %08x %08x", (unsigned)value, (unsigned)fence[0],
        (unsigned)fence[1]);
    return 0;
}

/* A and B: the CPU looks as soon as the timestamp of the given pipeline event appears. */
static int cpu_check(const char *name, uint32_t event, GX2ContextState *ctx)
{
    int incomplete = 0;
    say("%s: running", name);
    for (int r = 0; r < ROUNDS; r++) {
        const uint32_t seed = 1000u * r + event + 1u, value = ++sequence;
        clear_fence();
        start(seed);
        const OSTime t0 = OSGetTime();
        GX2SubmitUserTimeStamp((uint64_t *)(void *)fence, value, event, FALSE);
        GX2Flush();
        const int ok = arrived(value);
        const uint32_t us = (uint32_t)OSTicksToMicroseconds(OSGetTime() - t0);
        DCInvalidateRange(export_buf, BYTES);
        const uint32_t bad = unfinished(export_buf, seed, 64);
        GX2DrawDone();
        DCInvalidateRange(export_buf, BYTES);
        const uint32_t after = unfinished(export_buf, seed, 1);
        leave_compute(ctx);
        say("%s: round %d: timestamp after %u us, %u of %u samples unfinished; %u words wrong after GX2DrawDone", name, r,
            (unsigned)us, (unsigned)bad, (unsigned)(WORDS / 64u), (unsigned)after);
        if (!ok || after) return -1;
        incomplete += bad != 0;
    }
    say("%s: unfinished in %d of %d rounds", name, incomplete, ROUNDS);
    return incomplete;
}

/* PM4 CP_DMA: the command processor copies, swapping to big-endian, and goes on when the copy is done (CP_SYNC). */
static void dma_copy(void *dst, const void *src, uint32_t bytes)
{
    static __attribute__((aligned(64))) uint32_t packet[16];
    packet[0] = 0xC0044100u;
    packet[1] = OSEffectiveToPhysical((uint32_t)(uintptr_t)src);
    packet[2] = 0x80000000u;
    packet[3] = OSEffectiveToPhysical((uint32_t)(uintptr_t)dst);
    packet[4] = 0;
    packet[5] = (2u << 24) | bytes;
    DCFlushRange(packet, 24);
    GX2CopyDisplayList(packet, 24);
}

/* C1 and C2: the GPU copies the output right after the dispatch, with or without the fence in between. */
static int gpu_check(const char *name, int use_fence, GX2ContextState *ctx)
{
    int incomplete = 0;
    say("%s: running", name);
    for (int r = 0; r < ROUNDS; r++) {
        const uint32_t seed = 1000u * r + 100u + use_fence, value = ++sequence;
        clear_fence();
        start(seed);
        if (use_fence) {
            GX2SubmitUserTimeStamp((uint64_t *)(void *)fence, value, PIPE_BOTTOM_AFTER_FLUSH, FALSE);
            GX2SetGPUFence(&fence[fence_word], 0xFFFFFFFFu, GX2_COMPARE_FUNC_GEQUAL, value);
        }
        GX2Invalidate(GX2_INVALIDATE_MODE_EXPORT_BUFFER, export_buf, BYTES);
        dma_copy(copy_buf, export_buf, BYTES);
        GX2DrawDone();
        DCInvalidateRange(copy_buf, BYTES);
        /* the copy is big-endian */
        uint32_t bad = 0;
        for (uint32_t i = 0; i < WORDS; i++) bad += copy_buf[i] != (i + seed) * lcg_mul + lcg_add;
        DCInvalidateRange(export_buf, BYTES);
        const uint32_t after = unfinished(export_buf, seed, 1);
        leave_compute(ctx);
        say("%s: round %d: %u words wrong in the copy, %u in the source after GX2DrawDone", name, r, (unsigned)bad,
            (unsigned)after);
        if (after) return -1;
        incomplete += bad != 0;
    }
    say("%s: unfinished in %d of %d rounds", name, incomplete, ROUNDS);
    return incomplete;
}

int main(void)
{
    WHBProcInit();
    WHBLogUdpInit();
    if (WHBMountSdCard()) snprintf(log_path, sizeof(log_path), "%s/compute_fence.txt", WHBGetSdCardMountPath());
    if (log_path[0]) remove(log_path);
    say("start");
    WHBGfxInit();
    show(0.0f, 0.0f, 0.5f);

    GX2ContextState *ctx = memalign(GX2_CONTEXT_STATE_ALIGNMENT, sizeof(GX2ContextState));
    GX2SetupContextStateEx(ctx, TRUE);
    GX2SetContextState(ctx);

    export_buf = memalign(GX2_EXPORT_BUFFER_ALIGNMENT, BYTES);
    copy_buf = memalign(GX2_EXPORT_BUFFER_ALIGNMENT, BYTES);
    table = memalign(GX2_UNIFORM_BLOCK_ALIGNMENT, 512);
    memset(table, 0, 512);
    table[1] = __builtin_bswap32(WORDS); /* binding 0: the output, at dword 0 of the export buffer */
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_UNIFORM_BLOCK, table, 512);
    memset(fence, 0, sizeof(fence));
    DCFlushRange(fence, sizeof(fence));
    for (uint32_t i = 0; i < ITERS; i++) { /* the kernel's LCG in closed form */
        lcg_mul *= 1664525u;
        lcg_add = lcg_add * 1664525u + 1013904223u;
    }

    int a = -1, b = -1, c1 = -1, c2 = -1;
    if (!export_buf || !copy_buf || load()) {
        say("could not set up");
    } else {
        a = cpu_check("A control, TOP", PIPE_TOP, ctx);
        show(0.0f, 0.0f, 0.5f);
        if (a >= 0) b = cpu_check("B BOTTOM_AFTER_FLUSH", PIPE_BOTTOM_AFTER_FLUSH, ctx);
        show(0.0f, 0.0f, 0.5f);
        /* the fence waits for a timestamp: only if timestamps do arrive (B), or the GPU would wait for ever */
        if (b >= 0) c1 = gpu_check("C1 control, copy without fence", 0, ctx);
        show(0.0f, 0.0f, 0.5f);
        if (c1 >= 0) c2 = gpu_check("C2 copy after the fence", 1, ctx);
    }
    float red = 0.6f, green = 0.0f;
    if (b == 0 && c2 == 0) {
        const int conclusive = a > 0 && c1 > 0;
        red = conclusive ? 0.0f : 0.6f;
        green = 0.5f;
        say(conclusive ? "=== PASS: the fence waits for compute, and both controls fail without it"
                       : "=== INCONCLUSIVE: complete, but a control saw complete output too");
    } else {
        say("=== FAIL: A %d, B %d, C1 %d, C2 %d (rounds unfinished, -1 = not run or broken)", a, b, c1, c2);
    }
    say("done. HOME quits.");

    while (WHBProcIsRunning()) show(red, green, 0.0f);
    WHBGfxShutdown();
    WHBUnmountSdCard();
    WHBLogUdpDeinit();
    WHBProcShutdown();
    return 0;
}
