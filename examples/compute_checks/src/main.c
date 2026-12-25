/* Copyright (c) 2026 n3kosempai
 * SPDX-License-Identifier: Zlib
 *
 * compute_checks: what a compute driver needs from the hardware, one independent check each:
 *   1 draw after a compute dispatch      5 compute reads a texture
 *   2 draw vertices written by compute   6 compute writes an image, copied to a tiled texture
 *   3 several writable buffers           7 shared memory inside a work group
 *   4 compute reads another's output
 *   8 partial write of a CPU buffer, converting the byte order with a copy kernel
 *   9 the same with the GPU's DMA copy (CP_DMA), which may hang: it runs last
 * Screen: one bar per check, from the top: GREEN pass, RED fail, YELLOW skipped because it hung in the previous run.
 * Log: sd:/compute_checks.txt (and UDP), written before each step. HOME quits. */
#include <coreinit/cache.h>
#include <coreinit/memorymap.h>
#include <gx2/clear.h>
#include <gx2/displaylist.h>
#include <gx2/draw.h>
#include <gx2/event.h>
#include <gx2/mem.h>
#include <gx2/registers.h>
#include <gx2/state.h>
#include <gx2/surface.h>
#include <gx2/utils.h>
#include <whb/gfx.h>
#include <whb/log.h>
#include <whb/log_udp.h>
#include <whb/proc.h>
#include <whb/sdcard.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "compute_gsh.h"
#include "compute_gx2.h"
#include "shaders_gsh.h"

#define SENTINEL 0xDEADBEEFu
#define CHECKS   9
#define SWAP(x)  __builtin_bswap32(x)

static char log_path[512], state_path[512];
static GX2ContextState *ctx;
static WHBGfxShaderGroup color_be, color_le; /* vertex data in CPU order, and as compute writes it */

static void append(const char *path, const char *line)
{
    FILE *f = path[0] ? fopen(path, "a") : NULL;
    if (f) {
        fprintf(f, "%s\n", line);
        fclose(f);
    }
}

static void say(const char *fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    WHBLogPrintf("compute_checks: %s", line);
    append(log_path, line);
}

static void *alloc(uint32_t align, uint32_t size)
{
    void *p = memalign(align, size);
    if (!p) {
        say("out of memory (%u bytes)", (unsigned)size);
        abort();
    }
    memset(p, 0, size);
    return p;
}

/* ---------- compute ---------- */

typedef struct { GX2ComputeShader *cs; } Shader;

static Shader load(const void *gsh, size_t size, const char *name)
{
    CgshBlocks b;
    Shader s = { NULL };
    if (cgsh_find(gsh, size, &b)) {
        say("%s: not a compute .gsh", name);
        return s;
    }
    void *header = alloc(64, b.header_size);
    void *program = alloc(GX2_SHADER_PROGRAM_ALIGNMENT, b.program_size);
    if (cgsh_relocate(&b, header, (uint32_t)(uintptr_t)header)) {
        say("%s: bad relocations", name);
        return s;
    }
    memcpy(program, b.program, b.program_size);
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, program, b.program_size);
    s.cs = header;
    s.cs->program = program;
    s.cs->size = b.program_size;
    return s;
}

/* An export buffer filled with the sentinel. 'words' must be a multiple of 64. */
static uint32_t *export_alloc(uint32_t words)
{
    uint32_t *p = alloc(GX2_EXPORT_BUFFER_ALIGNMENT, words * 4);
    for (uint32_t i = 0; i < words; i++) p[i] = SENTINEL;
    DCFlushRange(p, words * 4);
    return p;
}

/* Uniform block 15: per binding {base, size, row pitch, layer pitch}, {width, height, layers, 0}, little-endian. */
static void layout(uint32_t *t, uint32_t binding, uint32_t base, uint32_t size, uint32_t pitch, uint32_t w, uint32_t h)
{
    uint32_t *e = t + binding * 8;
    e[0] = SWAP(base); e[1] = SWAP(size); e[2] = SWAP(pitch); e[3] = SWAP(pitch * h);
    e[4] = SWAP(w);    e[5] = SWAP(h);    e[6] = SWAP(1u);    e[7] = 0;
}

static void compute_begin(const Shader *s, void *export_buf, uint32_t words, uint32_t *table)
{
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_UNIFORM_BLOCK, table, 512);
    GX2SetShaderMode(GX2_SHADER_MODE_COMPUTE_SHADER);
    GX2SetShaderExportBuffer(export_buf, words * 4);
    GX2SetComputeShader(s->cs);
    GX2SetComputeUniformBlock(15, 512, table);
}

/* A read-only buffer in the vertex bank. 'swap' 2 (8IN32) for data written by the CPU, 0 for data written by compute. */
static void set_input_buffer(uint32_t binding, const void *data, uint32_t size, uint32_t swap)
{
    static __attribute__((aligned(64))) uint32_t packet[16];
    GX2Invalidate(GX2_INVALIDATE_MODE_TEXTURE, (void *)data, size);
    packet[0] = 0xC0076D00u;
    packet[1] = 0x460u + 7u * binding;
    packet[2] = OSEffectiveToPhysical((uint32_t)(uintptr_t)data);
    packet[3] = size - 1u;
    packet[4] = (4u << 8) | (13u << 20) | (1u << 26) | (swap << 30);
    packet[5] = 1u;
    packet[6] = 0;
    packet[7] = 0;
    packet[8] = 0xC0000000u;
    DCFlushRange(packet, 36);
    GX2CopyDisplayList(packet, 36);
}

static int compute_end(uint32_t gx, uint32_t gy, void *export_buf, uint32_t words)
{
    static __attribute__((aligned(GX2_DISPATCH_PARAMS_ALIGNMENT))) GX2DispatchParams dispatch;
    dispatch.groupCountX = gx; dispatch.groupCountY = gy; dispatch.groupCountZ = 1;
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_TEXTURE, &dispatch, sizeof(dispatch));
    say("  dispatch %u x %u", (unsigned)gx, (unsigned)gy);
    GX2DispatchCompute(&dispatch);
    GX2Invalidate(GX2_INVALIDATE_MODE_EXPORT_BUFFER, export_buf, words * 4);
    const BOOL done = GX2DrawDone();
    GX2SetShaderExportBuffer(NULL, 0);
    GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
    GX2SetContextState(ctx);
    DCInvalidateRange(export_buf, words * 4);
    if (!done) say("  GX2DrawDone timed out");
    return done;
}

/* Exported words are little-endian. */
static int compare(const char *what, const uint32_t *out, uint32_t n, uint32_t (*expected)(uint32_t))
{
    uint32_t good = 0, untouched = 0, first_bad = n;
    for (uint32_t i = 0; i < n; i++) {
        if (SWAP(out[i]) == expected(i)) good++;
        else if (first_bad == n) first_bad = i;
        untouched += out[i] == SENTINEL;
    }
    say("  %s: %u of %u right, %u untouched", what, (unsigned)good, (unsigned)n, (unsigned)untouched);
    if (first_bad < n) {
        say("  first wrong at %u: read %08x, expected %08x", (unsigned)first_bad, (unsigned)SWAP(out[first_bad]),
            (unsigned)expected(first_bad));
    }
    return good == n;
}

static uint32_t exp_fill(uint32_t i) { return i * 5u + 1u; }

/* ---------- graphics ---------- */

#define TARGET 64

static GX2ColorBuffer target;

static void target_init(void)
{
    memset(&target, 0, sizeof(target));
    target.surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
    target.surface.width = TARGET;
    target.surface.height = TARGET;
    target.surface.depth = 1;
    target.surface.mipLevels = 1;
    target.surface.format = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
    target.surface.aa = GX2_AA_MODE1X;
    target.surface.use = (GX2SurfaceUse)(GX2_SURFACE_USE_TEXTURE | GX2_SURFACE_USE_COLOR_BUFFER);
    target.surface.tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
    GX2CalcSurfaceSizeAndAlignment(&target.surface);
    GX2InitColorBufferRegs(&target);
    target.surface.image = alloc(target.surface.alignment, target.surface.imageSize);
    DCFlushRange(target.surface.image, target.surface.imageSize);
}

static void vertex(float *v, float x, float y, const float *rgb)
{
    v[0] = x; v[1] = y; v[2] = rgb[0]; v[3] = rgb[1]; v[4] = rgb[2]; v[5] = 1.0f;
}

static void quad(float *v, float x0, float y0, float x1, float y1, const float *rgb)
{
    vertex(v, x0, y0, rgb);      vertex(v + 6, x1, y0, rgb);  vertex(v + 12, x1, y1, rgb);
    vertex(v + 18, x0, y0, rgb); vertex(v + 24, x1, y1, rgb); vertex(v + 30, x0, y1, rgb);
}

static float *quad_buffer(float r, float g, float b)
{
    const float rgb[3] = { r, g, b };
    float *v = alloc(GX2_VERTEX_BUFFER_ALIGNMENT, 256);
    quad(v, -1, -1, 1, 1, rgb);
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, v, 144);
    return v;
}

static void bind_color_shader(const WHBGfxShaderGroup *g)
{
    GX2SetFetchShader(&g->fetchShader);
    GX2SetVertexShader(g->vertexShader);
    GX2SetPixelShader(g->pixelShader);
}

static void clear_target(void)
{
    GX2ClearColor(&target, 0.0f, 0.0f, 0.0f, 1.0f);
    GX2SetContextState(ctx);
}

static void bind_target(const WHBGfxShaderGroup *g)
{
    GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
    GX2SetColorBuffer(&target, GX2_RENDER_TARGET_0);
    GX2SetViewport(0, 0, TARGET, TARGET, 0.0f, 1.0f);
    GX2SetScissor(0, 0, TARGET, TARGET);
    GX2SetDepthOnlyControl(FALSE, FALSE, GX2_COMPARE_FUNC_ALWAYS);
    GX2SetCullOnlyControl(GX2_FRONT_FACE_CCW, FALSE, FALSE);
    bind_color_shader(g);
}

/* Draws the 6 vertices and returns the centre pixel, 0xRRGGBBAA. */
static uint32_t draw_and_read(const void *vertices)
{
    GX2SetAttribBuffer(0, 144, 24, vertices);
    GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 6, 0, 1);
    GX2Invalidate(GX2_INVALIDATE_MODE_COLOR_BUFFER, target.surface.image, target.surface.imageSize);
    GX2DrawDone();
    DCInvalidateRange(target.surface.image, target.surface.imageSize);
    return ((const uint32_t *)target.surface.image)[(TARGET / 2) * target.surface.pitch + TARGET / 2];
}

/* ---------- the checks ---------- */

static int check_draw_after_compute(void)
{
    Shader fill = load(fill_gsh, sizeof(fill_gsh), "fill");
    uint32_t *out = export_alloc(64), *table = alloc(GX2_UNIFORM_BLOCK_ALIGNMENT, 512);
    float *red = quad_buffer(1, 0, 0), *green = quad_buffer(0, 1, 0);
    layout(table, 0, 0, 64, 0, 0, 0);

    clear_target();
    bind_target(&color_be);
    const uint32_t before = draw_and_read(red);
    say("  before the dispatch: %08x (expected ff0000ff)", (unsigned)before);
    compute_begin(&fill, out, 64, table);
    int ok = compute_end(1, 1, out, 64) && compare("dispatch in between", out, 64, exp_fill);
    /* only the shader mode and the context state were restored: does the graphics state come back with them? */
    const uint32_t restored = draw_and_read(green);
    say("  after, context state only: %08x (expected 00ff00ff)", (unsigned)restored);
    if (restored != 0x00ff00ffu) {
        bind_target(&color_be);
        say("  after, everything bound again: %08x", (unsigned)draw_and_read(green));
    }
    /* The context state alone is known not to be enough: what counts is that binding everything again works. */
    uint32_t rebound = restored;
    if (restored != 0x00ff00ffu) {
        clear_target();
        bind_target(&color_be);
        rebound = draw_and_read(green);
    }
    return ok && before == 0xff0000ffu && rebound == 0x00ff00ffu;
}

static int check_compute_vertices(void)
{
    Shader s = load(quad_gsh, sizeof(quad_gsh), "quad");
    uint32_t *out = export_alloc(64), *table = alloc(GX2_UNIFORM_BLOCK_ALIGNMENT, 512);
    layout(table, 0, 0, 64, 0, 0, 0);
    compute_begin(&s, out, 64, table);
    if (!compute_end(1, 1, out, 64)) return 0;
    say("  first vertex written: %08x %08x %08x %08x", (unsigned)SWAP(out[0]), (unsigned)SWAP(out[1]), (unsigned)SWAP(out[2]),
        (unsigned)SWAP(out[3]));
    GX2Invalidate(GX2_INVALIDATE_MODE_ATTRIBUTE_BUFFER, out, 256);
    clear_target();
    bind_target(&color_le);
    const uint32_t pixel = draw_and_read(out);
    say("  pixel with no endian swap: %08x (expected 0000ffff)", (unsigned)pixel);
    if (pixel != 0x0000ffffu) {
        clear_target();
        bind_target(&color_be);
        say("  pixel with 32-bit swap: %08x", (unsigned)draw_and_read(out));
    }
    return pixel == 0x0000ffffu;
}

static uint32_t exp_multi(uint32_t i)
{
    if (i < 256) return i + 256u;
    if (i < 512) return (i - 256) * 2u;
    return (i - 512) / 4 + (i - 512) % 4;
}

static int check_multi_buffers(void)
{
    Shader s = load(multi_gsh, sizeof(multi_gsh), "multi");
    uint32_t *out = export_alloc(2048), *table = alloc(GX2_UNIFORM_BLOCK_ALIGNMENT, 512);
    layout(table, 0, 0, 256, 0, 0, 0);
    layout(table, 1, 256, 256, 0, 0, 0);
    layout(table, 2, 512, 1024, 0, 0, 0);
    compute_begin(&s, out, 2048, table);
    if (!compute_end(2, 2, out, 2048)) return 0;
    int ok = compare("three buffers", out, 1536, exp_multi);
    uint32_t dirty = 0;
    for (uint32_t i = 1536; i < 2048; i++) dirty += out[i] != SENTINEL;
    say("  words written past the last buffer: %u", (unsigned)dirty);
    return ok && !dirty;
}

static uint32_t exp_chain(uint32_t i) { return exp_fill(i) + 1000u; }

static int check_chain(void)
{
    Shader fill = load(fill_gsh, sizeof(fill_gsh), "fill"), chain = load(chain_gsh, sizeof(chain_gsh), "chain");
    uint32_t *first = export_alloc(64), *second = export_alloc(64);
    uint32_t *t1 = alloc(GX2_UNIFORM_BLOCK_ALIGNMENT, 512), *t2 = alloc(GX2_UNIFORM_BLOCK_ALIGNMENT, 512);
    layout(t1, 0, 0, 64, 0, 0, 0);
    layout(t2, 0, 0, 64, 0, 0, 0);
    layout(t2, 1, 0, 64, 0, 0, 0);
    compute_begin(&fill, first, 64, t1);
    if (!compute_end(1, 1, first, 64)) return 0;
    compute_begin(&chain, second, 64, t2);
    set_input_buffer(1, first, 256, 0);
    if (!compute_end(1, 1, second, 64)) return 0;
    return compare("second kernel", second, 64, exp_chain);
}

static uint32_t exp_texel(uint32_t i)
{
    const uint32_t x = i % 8, y = i / 8;
    return ((x * 16 + 1) << 24) | ((y * 16 + 2) << 16) | ((x + y) << 8) | 0xffu;
}

static int check_texture_read(void)
{
    Shader s = load(texread_gsh, sizeof(texread_gsh), "texread");
    static GX2Texture tex;
    static GX2Sampler sampler;
    tex.surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
    tex.surface.width = 8;
    tex.surface.height = 8;
    tex.surface.depth = 1;
    tex.surface.mipLevels = 1;
    tex.surface.format = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
    tex.surface.use = GX2_SURFACE_USE_TEXTURE;
    tex.surface.tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
    tex.viewNumMips = 1;
    tex.viewNumSlices = 1;
    tex.compMap = 0x00010203;
    GX2CalcSurfaceSizeAndAlignment(&tex.surface);
    GX2InitTextureRegs(&tex);
    tex.surface.image = alloc(tex.surface.alignment, tex.surface.imageSize);
    for (uint32_t i = 0; i < 64; i++) {
        ((uint32_t *)tex.surface.image)[(i / 8) * tex.surface.pitch + i % 8] = exp_texel(i);
    }
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE, tex.surface.image, tex.surface.imageSize);
    GX2InitSampler(&sampler, GX2_TEX_CLAMP_MODE_CLAMP, GX2_TEX_XY_FILTER_MODE_POINT);
    if (!s.cs->samplerVarCount) {
        say("  the shader declares no sampler");
        return 0;
    }
    const uint32_t unit = s.cs->samplerVars[0].location;
    say("  sampler unit %u", (unsigned)unit);

    uint32_t *out = export_alloc(64), *table = alloc(GX2_UNIFORM_BLOCK_ALIGNMENT, 512);
    layout(table, 0, 0, 64, 0, 0, 0);
    compute_begin(&s, out, 64, table);
    GX2SetComputeTexture(&tex, unit);
    GX2SetComputeSampler(&sampler, unit);
    if (!compute_end(1, 1, out, 64)) return 0;
    return compare("texels", out, 64, exp_texel);
}

#define IMG_W 64
#define IMG_H 16

/* r = x, g = y, b = x + y, a = 255, as the bytes of an RGBA8 texel read by the CPU */
static uint32_t exp_pixel(uint32_t i)
{
    const uint32_t x = i % IMG_W, y = i / IMG_W;
    return (x << 24) | (y << 16) | ((x + y) << 8) | 0xffu;
}
/* the same texel seen as the little-endian word the shader exports */
static uint32_t exp_export(uint32_t i) { return SWAP(exp_pixel(i)); }

static void image_surface(GX2Surface *s, GX2TileMode tile, void *image)
{
    memset(s, 0, sizeof(*s));
    s->dim = GX2_SURFACE_DIM_TEXTURE_2D;
    s->width = IMG_W;
    s->height = IMG_H;
    s->depth = 1;
    s->mipLevels = 1;
    s->format = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
    s->use = (GX2SurfaceUse)(GX2_SURFACE_USE_TEXTURE | GX2_SURFACE_USE_COLOR_BUFFER);
    s->tileMode = tile;
    GX2CalcSurfaceSizeAndAlignment(s);
    s->image = image ? image : alloc(s->alignment, s->imageSize);
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE, s->image, s->imageSize);
}

static int check_image_write(void)
{
    Shader s = load(image_gsh, sizeof(image_gsh), "image");
    uint32_t *out = export_alloc(IMG_W * IMG_H), *table = alloc(GX2_UNIFORM_BLOCK_ALIGNMENT, 512);
    layout(table, 0, 0, IMG_W * IMG_H, IMG_W, IMG_W, IMG_H);
    compute_begin(&s, out, IMG_W * IMG_H, table);
    if (!compute_end(IMG_W / 8, IMG_H / 8, out, IMG_W * IMG_H)) return 0;
    int ok = compare("exported pixels", out, IMG_W * IMG_H, exp_export);

    GX2Surface linear, tiled, back;
    image_surface(&linear, GX2_TILE_MODE_LINEAR_ALIGNED, NULL);
    say("  linear pitch %u, size %u", (unsigned)linear.pitch, (unsigned)linear.imageSize);
    if (linear.pitch != IMG_W) return 0;
    free(linear.image);
    linear.image = out;
    image_surface(&tiled, GX2_TILE_MODE_DEFAULT, NULL);
    image_surface(&back, GX2_TILE_MODE_LINEAR_ALIGNED, NULL);
    say("  copy to tile mode %u and back", (unsigned)tiled.tileMode);
    GX2Invalidate(GX2_INVALIDATE_MODE_TEXTURE, out, IMG_W * IMG_H * 4);
    GX2CopySurface(&linear, 0, 0, &tiled, 0, 0);
    GX2CopySurface(&tiled, 0, 0, &back, 0, 0);
    GX2SetContextState(ctx);
    GX2DrawDone();
    DCInvalidateRange(back.image, back.imageSize);
    const uint32_t *px = back.image;
    uint32_t good = 0;
    for (uint32_t i = 0; i < IMG_W * IMG_H; i++) good += px[(i / IMG_W) * back.pitch + i % IMG_W] == exp_pixel(i);
    say("  after the copies: %u of %u right, pixel(1,0) %08x", (unsigned)good, (unsigned)(IMG_W * IMG_H), (unsigned)px[1]);
    return ok && good == IMG_W * IMG_H;
}

static uint32_t exp_shared(uint32_t i) { return ((i / 64) * 64 + (63 - i % 64)) * 3u + 7u; }

static int check_shared(void)
{
    Shader s = load(shared_gsh, sizeof(shared_gsh), "shared");
    uint32_t *out = export_alloc(256), *table = alloc(GX2_UNIFORM_BLOCK_ALIGNMENT, 512);
    say("  waves per SIMD %u", (unsigned)s.cs->wavesPerSimd);
    layout(table, 0, 0, 256, 0, 0, 0);
    compute_begin(&s, out, 256, table);
    if (!compute_end(4, 1, out, 256)) return 0;
    return compare("opposite lane", out, 256, exp_shared);
}

/* ---------- byte order of partially written buffers ----------
 * The CPU writes big-endian, compute exports little-endian. A kernel that writes part of a buffer works on a copy of it in the
 * export region, converted to export order before the dispatch and back after it. */

#define BUF_WORDS 64

static uint32_t cpu_value(uint32_t i)    { return 0xA1B2C300u + i; }                       /* what the CPU uploaded */
static uint32_t mixed_value(uint32_t i)  { return i % 2 ? cpu_value(i) : 0xCAFE0000u + i / 2; } /* after the partial write */

static uint32_t *cpu_buffer(void)
{
    uint32_t *p = export_alloc(BUF_WORDS);
    for (uint32_t i = 0; i < BUF_WORDS; i++) p[i] = cpu_value(i);
    DCFlushRange(p, BUF_WORDS * 4);
    return p;
}

/* Reads the buffer as the CPU would: plain words, no swap. */
static int compare_cpu(const char *what, const uint32_t *buf, uint32_t (*expected)(uint32_t))
{
    uint32_t good = 0;
    for (uint32_t i = 0; i < BUF_WORDS; i++) good += buf[i] == expected(i);
    say("  %s: %u of %u right, words 0..1 = %08x %08x", what, (unsigned)good, BUF_WORDS, (unsigned)buf[0], (unsigned)buf[1]);
    return good == BUF_WORDS;
}

static int kernel_copy(const Shader *copy, void *dst, const void *src)
{
    uint32_t *t = alloc(GX2_UNIFORM_BLOCK_ALIGNMENT, 512);
    layout(t, 0, 0, BUF_WORDS, 0, 0, 0);
    layout(t, 1, 0, BUF_WORDS, 0, 0, 0);
    DCFlushRange(dst, BUF_WORDS * 4);
    compute_begin(copy, dst, BUF_WORDS, t);
    set_input_buffer(1, src, BUF_WORDS * 4, 2);
    const int done = compute_end(1, 1, dst, BUF_WORDS);
    free(t);
    return done;
}

static int partial_write(const Shader *partial, uint32_t *region)
{
    uint32_t *t = alloc(GX2_UNIFORM_BLOCK_ALIGNMENT, 512);
    layout(t, 0, 0, BUF_WORDS, 0, 0, 0);
    compute_begin(partial, region, BUF_WORDS, t);
    const int done = compute_end(1, 1, region, BUF_WORDS);
    free(t);
    return done;
}

static int check_copy_kernel(void)
{
    Shader copy = load(copy_gsh, sizeof(copy_gsh), "copy"), partial = load(partial_gsh, sizeof(partial_gsh), "partial");
    uint32_t *buf = cpu_buffer(), *region = export_alloc(BUF_WORDS);
    if (!kernel_copy(&copy, region, buf)) return 0;
    int ok = compare("copy into the export region", region, BUF_WORDS, cpu_value);
    if (!partial_write(&partial, region) || !kernel_copy(&copy, buf, region)) return 0;
    return compare_cpu("buffer after copying back", buf, mixed_value) && ok;
}

/* PM4 CP_DMA: a copy done by the command processor. 'command' holds the swap bits above the byte count. */
static void dma_copy(void *dst, const void *src, uint32_t bytes, uint32_t command)
{
    static __attribute__((aligned(64))) uint32_t packet[16];
    DCFlushRange(dst, bytes);
    packet[0] = 0xC0044100u;
    packet[1] = OSEffectiveToPhysical((uint32_t)(uintptr_t)src);
    packet[2] = 0x80000000u; /* CP_SYNC */
    packet[3] = OSEffectiveToPhysical((uint32_t)(uintptr_t)dst);
    packet[4] = 0;
    packet[5] = command | bytes;
    DCFlushRange(packet, 24);
    GX2CopyDisplayList(packet, 24);
    GX2DrawDone();
    DCInvalidateRange(dst, bytes);
}

static int check_dma_copy(void)
{
    static const struct { const char *name; uint32_t command; } swaps[] = {
        { "destination swap (2 << 24)", 2u << 24 }, { "source swap (2 << 22)", 2u << 22 },
    };
    Shader partial = load(partial_gsh, sizeof(partial_gsh), "partial");
    uint32_t *buf = cpu_buffer(), *region = export_alloc(BUF_WORDS);
    say("  DMA with no swap");
    dma_copy(region, buf, BUF_WORDS * 4, 0);
    if (!compare_cpu("plain copy", region, cpu_value)) return 0;
    for (int k = 0; k < 2; k++) {
        say("  DMA with %s", swaps[k].name);
        for (uint32_t i = 0; i < BUF_WORDS; i++) region[i] = SENTINEL;
        dma_copy(region, buf, BUF_WORDS * 4, swaps[k].command);
        if (!compare("copy into the export region", region, BUF_WORDS, cpu_value)) continue;
        if (!partial_write(&partial, region)) return 0;
        dma_copy(buf, region, BUF_WORDS * 4, swaps[k].command);
        return compare_cpu("buffer after copying back", buf, mixed_value);
    }
    return 0;
}

/* ---------- main ---------- */

typedef enum { FAIL, PASS, HUNG } Result;

/* The state file holds "B n" before check n and "E n" after it: a B without E means that check hung. */
static int hung_before(int n)
{
    FILE *f = fopen(state_path, "r");
    if (!f) return 0;
    char kind;
    int k, begun = 0;
    while (fscanf(f, " %c %d", &kind, &k) == 2) {
        if (k == n) begun = kind == 'B';
    }
    fclose(f);
    return begun;
}

static int load_color(WHBGfxShaderGroup *g, GX2EndianSwapMode swap)
{
    if (!WHBGfxLoadGFDShaderGroup(g, 0, color_gsh) ||
        !WHBGfxInitShaderAttribute(g, "in_pos", 0, 0, GX2_ATTRIB_FORMAT_FLOAT_32_32) ||
        !WHBGfxInitShaderAttribute(g, "in_color", 0, 8, GX2_ATTRIB_FORMAT_FLOAT_32_32_32_32)) {
        return 0;
    }
    for (uint32_t i = 0; i < g->numAttributes; i++) g->attributes[i].endianSwap = swap;
    return WHBGfxInitFetchShader(g);
}

int main(void)
{
    static const struct { const char *name; int (*run)(void); } checks[CHECKS] = {
        { "draw after compute", check_draw_after_compute }, { "draw compute vertices", check_compute_vertices },
        { "several writable buffers", check_multi_buffers }, { "compute reads compute", check_chain },
        { "compute reads a texture", check_texture_read },   { "compute writes an image", check_image_write },
        { "shared memory", check_shared },                   { "byte order: copy kernel", check_copy_kernel },
        { "byte order: DMA copy", check_dma_copy },
    };
    Result result[CHECKS];

    WHBProcInit();
    WHBLogUdpInit();
    if (WHBMountSdCard()) {
        snprintf(log_path, sizeof(log_path), "%s/compute_checks.txt", WHBGetSdCardMountPath());
        snprintf(state_path, sizeof(state_path), "%s/compute_checks.state", WHBGetSdCardMountPath());
    }
    say("=== start");
    WHBGfxInit();
    ctx = alloc(GX2_CONTEXT_STATE_ALIGNMENT, sizeof(GX2ContextState));
    GX2SetupContextStateEx(ctx, TRUE);
    GX2SetContextState(ctx);
    target_init();
    const int graphics = load_color(&color_be, GX2_ENDIAN_SWAP_DEFAULT) && load_color(&color_le, GX2_ENDIAN_SWAP_NONE);
    if (!graphics) say("could not load the graphics shaders");

    for (int i = 0; i < CHECKS; i++) {
        char mark[16];
        if (hung_before(i + 1)) {
            say("check %d (%s): skipped, it hung in the previous run", i + 1, checks[i].name);
            result[i] = HUNG;
            continue;
        }
        say("check %d: %s", i + 1, checks[i].name);
        snprintf(mark, sizeof(mark), "B %d", i + 1);
        append(state_path, mark);
        GX2SetContextState(ctx);
        result[i] = graphics && checks[i].run() ? PASS : FAIL;
        snprintf(mark, sizeof(mark), "E %d", i + 1);
        append(state_path, mark);
        say("check %d: %s", i + 1, result[i] == PASS ? "PASS" : "FAIL");
    }
    if (state_path[0]) remove(state_path);
    say("=== done. HOME quits.");

    float *bars = alloc(GX2_VERTEX_BUFFER_ALIGNMENT, CHECKS * 144);
    for (int i = 0; i < CHECKS; i++) {
        const float rgb[3] = { result[i] == PASS ? 0.0f : 1.0f, result[i] == FAIL ? 0.0f : 0.8f, 0.0f };
        const float top = 0.92f - i * 0.21f;
        quad(bars + i * 36, -0.8f, top - 0.16f, 0.8f, top, rgb);
    }
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, bars, CHECKS * 144);

    while (WHBProcIsRunning()) {
        WHBGfxBeginRender();
        for (int screen = 0; screen < 2; screen++) {
            if (screen == 0) WHBGfxBeginRenderTV(); else WHBGfxBeginRenderDRC();
            WHBGfxClearColor(0.1f, 0.1f, 0.1f, 1.0f);
            if (graphics) {
                GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
                GX2SetDepthOnlyControl(FALSE, FALSE, GX2_COMPARE_FUNC_ALWAYS);
                GX2SetCullOnlyControl(GX2_FRONT_FACE_CCW, FALSE, FALSE);
                bind_color_shader(&color_be);
                GX2SetAttribBuffer(0, CHECKS * 144, 24, bars);
                GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, CHECKS * 6, 0, 1);
            }
            if (screen == 0) WHBGfxFinishRenderTV(); else WHBGfxFinishRenderDRC();
        }
        WHBGfxFinishRender();
    }
    WHBGfxShutdown();
    WHBUnmountSdCard();
    WHBLogUdpDeinit();
    WHBProcShutdown();
    return 0;
}
