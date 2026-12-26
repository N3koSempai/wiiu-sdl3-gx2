/* Copyright (c) 2026 n3kosempai
 * SPDX-License-Identifier: Zlib
 *
 * compute_rw_probe: can a kernel read, in the same dispatch, what it writes to the shader export buffer? The kernels read it
 * back with an uncached READ_MEM (R700 ISA 7.2), which the compiler only emits with the probe patch (rw-probe.patch).
 *   copy     reads one range, writes another (does the read work at all?)
 *   inplace  v = v * 3 + 1
 *   back     writes a word and reads it back
 *   chain    16 times v = v + 1
 * Each one is built twice: "order" (the read just comes after the write) and "ack" (acknowledged write + WAIT_ACK).
 * The log goes to sd:/compute_rw.txt and UDP, one line BEFORE each step, so a hang shows how far it got.
 * At the end the screens are GREEN (every test passed in one of the two builds) or RED; HOME quits. */
#include <coreinit/cache.h>
#include <coreinit/memorymap.h>
#include <gx2/clear.h>
#include <gx2/displaylist.h>
#include <gx2/draw.h>
#include <gx2/event.h>
#include <gx2/mem.h>
#include <gx2/state.h>
#include <gx2/swap.h>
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
#include "copy1_gsh.h"
#include "copy2_gsh.h"
#include "inplace1_gsh.h"
#include "inplace2_gsh.h"
#include "back1_gsh.h"
#include "back2_gsh.h"
#include "chain1_gsh.h"
#include "chain2_gsh.h"

#define SENTINEL 0xDEADBEEFu
#define N        1024u          /* invocations: 16 groups of 64 */
#define WORDS    (2u * N)
#define RUNS     20

static char log_path[512];

static void say(const char *fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    WHBLogPrintf("compute_probe: %s", line);
    FILE *f = log_path[0] ? fopen(log_path, "a") : NULL;
    if (f) {
        fprintf(f, "%s\n", line);
        fclose(f);
    }
}

typedef struct { GX2ComputeShader *cs; void *program; } Shader;

static int load(const void *gsh, size_t size, Shader *s)
{
    CgshBlocks b;
    if (cgsh_find(gsh, size, &b)) return -1;
    void *header = memalign(64, b.header_size);
    s->program = memalign(GX2_SHADER_PROGRAM_ALIGNMENT, b.program_size);
    if (!header || !s->program || cgsh_relocate(&b, header, (uint32_t)(uintptr_t)header)) return -1;
    memcpy(s->program, b.program, b.program_size);
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, s->program, b.program_size);
    s->cs = header;
    s->cs->program = s->program;
    s->cs->size = b.program_size;
    say("loaded: %u bytes, group %ux%ux%u, waves/simd %u", (unsigned)s->cs->size, (unsigned)s->cs->workGroupSizeX,
        (unsigned)s->cs->workGroupSizeY, (unsigned)s->cs->workGroupSizeZ, (unsigned)s->cs->wavesPerSimd);
    return 0;
}

/* Resource layout table (uniform block 15): 16 bindings x {uvec4 base/size/pitches, uvec4 dimensions}, little-endian. */
static uint32_t *layout_table(uint32_t out_dwords)
{
    uint32_t *t = memalign(GX2_UNIFORM_BLOCK_ALIGNMENT, 512);
    memset(t, 0, 512);
    t[0 * 8 + 1] = __builtin_bswap32(out_dwords); /* binding 0: output, at dword 0 of the export buffer */
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_UNIFORM_BLOCK, t, 512);
    return t;
}

typedef uint32_t (*WordFn)(uint32_t);
static uint32_t pre_seq(uint32_t i)     { return i < N ? i + 7u : SENTINEL; }
static uint32_t pre_sent(uint32_t i)    { (void)i; return SENTINEL; }
static uint32_t pre_zero(uint32_t i)    { return i < N ? 0u : SENTINEL; }
static uint32_t exp_copy(uint32_t i)    { return i < N ? i + 7u : (i - N) + 8u; }
static uint32_t exp_inplace(uint32_t i) { return i < N ? (i + 7u) * 3u + 1u : SENTINEL; }
static uint32_t exp_back(uint32_t i)    { return i < N ? i + 100u : (i - N) + 101u; }
static uint32_t exp_chain(uint32_t i)   { return i < N ? 16u : SENTINEL; }

/* One dispatch over a region prefilled by the CPU. The export buffer holds little-endian words. */
static int dispatch_once(const Shader *s, uint32_t *region, WordFn prefill, GX2ContextState *ctx)
{
    for (uint32_t i = 0; i < WORDS; i++) region[i] = __builtin_bswap32(prefill(i));
    DCFlushRange(region, WORDS * 4);
    static __attribute__((aligned(GX2_DISPATCH_PARAMS_ALIGNMENT))) GX2DispatchParams dispatch;
    dispatch.groupCountX = N / 64; dispatch.groupCountY = 1; dispatch.groupCountZ = 1;
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_TEXTURE, &dispatch, sizeof(dispatch));
    uint32_t *table = layout_table(WORDS);
    GX2SetContextState(ctx);
    GX2SetShaderMode(GX2_SHADER_MODE_COMPUTE_SHADER);
    GX2SetShaderExportBuffer(region, WORDS * 4);
    GX2SetComputeShader(s->cs);
    GX2SetComputeUniformBlock(15, 512, table);
    GX2DispatchCompute(&dispatch);
    GX2Invalidate(GX2_INVALIDATE_MODE_EXPORT_BUFFER, region, WORDS * 4);
    BOOL done = GX2DrawDone();
    GX2SetShaderExportBuffer(NULL, 0);
    GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
    GX2SetContextState(ctx);
    DCInvalidateRange(region, WORDS * 4);
    free(table);
    return done;
}

static int test(const char *name, const void *gsh, size_t size, uint32_t *region, WordFn prefill, WordFn expected,
                GX2ContextState *ctx)
{
    Shader s;
    say("%s: load", name);
    if (load(gsh, size, &s)) {
        say("%s: could not load", name);
        return 0;
    }
    int bad_runs = 0;
    say("%s: %d dispatches", name, RUNS);
    for (int run = 0; run < RUNS; run++) {
        if (!dispatch_once(&s, region, prefill, ctx)) {
            say("%s: run %d: GX2DrawDone failed", name, run);
            return 0;
        }
        uint32_t bad = 0, first = 0;
        for (uint32_t i = 0; i < WORDS; i++) {
            if (__builtin_bswap32(region[i]) != expected(i) && !bad++) first = i;
        }
        if (bad && !bad_runs++) {
            say("%s: run %d: %u of %u words wrong, first at %u: %08x instead of %08x", name, run, (unsigned)bad, (unsigned)WORDS,
                (unsigned)first, (unsigned)__builtin_bswap32(region[first]), (unsigned)expected(first));
            say("%s: words 0..3 = %08x %08x %08x %08x", name, (unsigned)__builtin_bswap32(region[0]),
                (unsigned)__builtin_bswap32(region[1]), (unsigned)__builtin_bswap32(region[2]),
                (unsigned)__builtin_bswap32(region[3]));
            say("%s: words N..N+3 = %08x %08x %08x %08x", name, (unsigned)__builtin_bswap32(region[N]),
                (unsigned)__builtin_bswap32(region[N + 1]), (unsigned)__builtin_bswap32(region[N + 2]),
                (unsigned)__builtin_bswap32(region[N + 3]));
        }
    }
    say("%s: %s (%d of %d runs wrong)", name, bad_runs ? "FAIL" : "PASS", bad_runs, RUNS);
    return !bad_runs;
}

int main(void)
{
    WHBProcInit();
    WHBLogUdpInit();
    if (WHBMountSdCard()) snprintf(log_path, sizeof(log_path), "%s/compute_rw.txt", WHBGetSdCardMountPath());
    if (log_path[0]) remove(log_path);
    say("start");
    WHBGfxInit();

    GX2ContextState *ctx = memalign(GX2_CONTEXT_STATE_ALIGNMENT, sizeof(GX2ContextState));
    GX2SetupContextStateEx(ctx, TRUE);
    GX2SetContextState(ctx);
    uint32_t *region = memalign(GX2_EXPORT_BUFFER_ALIGNMENT, WORDS * 4);

    /* all the "order" builds first: if waiting for acknowledgements hangs, their results are already in the log */
#define TEST(label, blob, pre, exp) test(label, blob, sizeof(blob), region, pre, exp, ctx)
    int a = TEST("copy/order", copy1_gsh, pre_seq, exp_copy);
    int b = TEST("inplace/order", inplace1_gsh, pre_seq, exp_inplace);
    int c = TEST("back/order", back1_gsh, pre_sent, exp_back);
    int d = TEST("chain/order", chain1_gsh, pre_zero, exp_chain);
    a |= TEST("copy/ack", copy2_gsh, pre_seq, exp_copy);
    b |= TEST("inplace/ack", inplace2_gsh, pre_seq, exp_inplace);
    c |= TEST("back/ack", back2_gsh, pre_sent, exp_back);
    d |= TEST("chain/ack", chain2_gsh, pre_zero, exp_chain);
    const int ok = a && b && c && d;
    say("result: %s. HOME quits.", ok ? "every test passed in some build" : "FAIL");

    const float red = ok ? 0.0f : 0.6f, green = ok ? 0.5f : 0.0f;
    while (WHBProcIsRunning()) {
        WHBGfxBeginRender();
        WHBGfxBeginRenderTV();
        WHBGfxClearColor(red, green, 0.0f, 1.0f);
        WHBGfxFinishRenderTV();
        WHBGfxBeginRenderDRC();
        WHBGfxClearColor(red, green, 0.0f, 1.0f);
        WHBGfxFinishRenderDRC();
        WHBGfxFinishRender();
    }
    WHBGfxShutdown();
    WHBUnmountSdCard();
    WHBLogUdpDeinit();
    WHBProcShutdown();
    return 0;
}
