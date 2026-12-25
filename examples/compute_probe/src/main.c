/* Copyright (c) 2026 n3kosempai
 * SPDX-License-Identifier: Zlib
 *
 * compute_probe: does a compute shader run on the Wii U? Two dispatches write to the shader export buffer; the CPU reads it back.
 *   T1  ids    64 invocations x 4 groups write their own id
 *   T2  scale  read-only input buffer + uniform block, 8x4 work groups (half a wave)
 * The log goes to sd:/compute_probe.txt and UDP, one line BEFORE each step, so a hang shows how far it got.
 * At the end the screens are GREEN (both passed) or RED; HOME quits. */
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
#include "ids_gsh.h"
#include "scale_gsh.h"

#define SENTINEL 0xDEADBEEFu /* what the output holds before the dispatch */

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

/* A read-only storage buffer in the vertex bank, which compute shares. GX2 has no call for it: raw SET_RESOURCE packet. */
static void set_input_buffer(uint32_t binding, const void *data, uint32_t size)
{
    static __attribute__((aligned(64))) uint32_t packet[16];
    packet[0] = 0xC0076D00u;
    packet[1] = 0x460u + 7u * binding;
    packet[2] = OSEffectiveToPhysical((uint32_t)(uintptr_t)data);
    packet[3] = size - 1u;
    packet[4] = (4u << 8) | (13u << 20) | (1u << 26) | (2u << 30); /* stride 4, FMT_32, INT, ENDIAN_8IN32 */
    packet[5] = 1u;
    packet[6] = 0;
    packet[7] = 0;
    packet[8] = 0xC0000000u; /* valid buffer */
    DCFlushRange(packet, 36);
    GX2CopyDisplayList(packet, 36);
}

/* Compares and reports. The byte order of exported words is one of the unknowns, so both are checked. */
static int check(const char *name, const uint32_t *out, uint32_t n, uint32_t (*expected)(uint32_t))
{
    uint32_t same = 0, swapped = 0, untouched = 0;
    for (uint32_t i = 0; i < n; i++) {
        same += out[i] == expected(i);
        swapped += __builtin_bswap32(out[i]) == expected(i);
        untouched += out[i] == SENTINEL;
    }
    say("%s: %u words, %u equal, %u equal byte-swapped, %u untouched", name, (unsigned)n, (unsigned)same, (unsigned)swapped,
        (unsigned)untouched);
    say("%s: out[0..3] = %08x %08x %08x %08x, out[last] = %08x", name, (unsigned)out[0], (unsigned)out[1], (unsigned)out[2],
        (unsigned)out[3], (unsigned)out[n - 1]);
    return same == n || swapped == n;
}

#define IDS_WORDS   256u /* 4 groups of 64 */
#define SCALE_WIDTH 32u  /* 4 groups of 8 */
#define SCALE_WORDS 512u /* x 4 groups of 4 rows */

static uint32_t expect_ids(uint32_t i)   { return 0xC0DE0000u + i; }
static uint32_t expect_scale(uint32_t i) { return (i + 7u) * 3u + 1u; }

static int run(const char *name, const Shader *s, uint32_t *export_buf, uint32_t words, uint32_t gx, uint32_t gy,
               const uint32_t *input, const uint32_t *params, GX2ContextState *ctx, uint32_t (*expected)(uint32_t))
{
    const uint32_t bytes = words * 4;
    for (uint32_t i = 0; i < words; i++) export_buf[i] = SENTINEL;
    DCFlushRange(export_buf, bytes);
    static __attribute__((aligned(GX2_DISPATCH_PARAMS_ALIGNMENT))) GX2DispatchParams dispatch;
    dispatch.groupCountX = gx; dispatch.groupCountY = gy; dispatch.groupCountZ = 1;
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU, &dispatch, sizeof(dispatch));
    uint32_t *table = layout_table(words);

    say("%s: set compute mode", name);
    GX2SetShaderMode(GX2_SHADER_MODE_COMPUTE_SHADER);
    say("%s: bind shader and resources", name);
    GX2SetShaderExportBuffer(export_buf, bytes);
    GX2SetComputeShader(s->cs);
    GX2SetComputeUniformBlock(15, 512, table);
    if (params) GX2SetComputeUniformBlock(0, 16, params);
    if (input) {
        GX2Invalidate(GX2_INVALIDATE_MODE_TEXTURE, (void *)input, bytes);
        set_input_buffer(1, input, bytes);
    }
    say("%s: dispatch %u x %u x 1", name, (unsigned)gx, (unsigned)gy);
    GX2DispatchCompute(&dispatch);
    GX2Invalidate(GX2_INVALIDATE_MODE_EXPORT_BUFFER, export_buf, bytes);
    say("%s: GX2DrawDone", name);
    BOOL done = GX2DrawDone();
    say("%s: GX2DrawDone returned %d", name, (int)done);
    GX2SetShaderExportBuffer(NULL, 0);
    GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
    GX2SetContextState(ctx);
    DCInvalidateRange(export_buf, bytes);
    free(table);
    return done && check(name, export_buf, words, expected);
}

int main(void)
{
    WHBProcInit();
    WHBLogUdpInit();
    if (WHBMountSdCard()) snprintf(log_path, sizeof(log_path), "%s/compute_probe.txt", WHBGetSdCardMountPath());
    if (log_path[0]) remove(log_path);
    say("start");
    WHBGfxInit();

    GX2ContextState *ctx = memalign(GX2_CONTEXT_STATE_ALIGNMENT, sizeof(GX2ContextState));
    GX2SetupContextStateEx(ctx, TRUE);
    GX2SetContextState(ctx);

    Shader ids, scale;
    uint32_t *out = memalign(GX2_EXPORT_BUFFER_ALIGNMENT, SCALE_WORDS * 4);
    uint32_t *input = memalign(GX2_EXPORT_BUFFER_ALIGNMENT, SCALE_WORDS * 4);
    static __attribute__((aligned(GX2_UNIFORM_BLOCK_ALIGNMENT))) uint32_t params[64];
    for (uint32_t i = 0; i < SCALE_WORDS; i++) input[i] = i + 7u;
    DCFlushRange(input, SCALE_WORDS * 4);
    params[0] = __builtin_bswap32(3u); /* factor */
    params[1] = __builtin_bswap32(SCALE_WIDTH);
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_UNIFORM_BLOCK, params, sizeof(params));

    int ok1 = 0, ok2 = 0;
    if (load(ids_gsh, sizeof(ids_gsh), &ids) || load(scale_gsh, sizeof(scale_gsh), &scale)) {
        say("could not load the shaders");
    } else {
        ok1 = run("T1", &ids, out, IDS_WORDS, IDS_WORDS / 64, 1, NULL, NULL, ctx, expect_ids);
        ok2 = run("T2", &scale, out, SCALE_WORDS, SCALE_WIDTH / 8, SCALE_WORDS / SCALE_WIDTH / 4, input, params, ctx, expect_scale);
    }
    say("result: T1 %s, T2 %s. HOME quits.", ok1 ? "PASS" : "FAIL", ok2 ? "PASS" : "FAIL");

    const float red = (ok1 && ok2) ? 0.0f : 0.6f, green = (ok1 && ok2) ? 0.5f : 0.0f;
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
