/* Copyright (c) 2026 n3kosempai
 * SPDX-License-Identifier: Zlib
 *
 * wut_compute_check: runs every compute declaration and loader function that wut declares, on the console, and checks every
 * word the kernels write. The log is sd:/wut_compute_check.txt (and UDP). A line is written BEFORE each dispatch, so if the
 * GPU hangs the last line names the test. The screens end green (all passed) or red. HOME quits. */
#include <coreinit/cache.h>
#include <coreinit/time.h>
#include <gfd.h>
#include <gx2/clear.h>
#include <gx2/draw.h>
#include <gx2/event.h>
#include <gx2/mem.h>
#include <gx2/sampler.h>
#include <gx2/shaders.h>
#include <gx2/state.h>
#include <gx2/surface.h>
#include <gx2/texture.h>
#include <gx2r/buffer.h>
#include <whb/gfx.h>
#include <whb/log.h>
#include <whb/log_udp.h>
#include <whb/proc.h>
#include <whb/sdcard.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "shaders_gsh.h"

#ifndef BUILD_INFO
#define BUILD_INFO "wut build not recorded"
#endif

#define MAX_WORDS 1024u
#define SENTINEL  0xDEADBEEFu

static char log_path[512];
static int tests, failed;

static __attribute__((aligned(GX2_EXPORT_BUFFER_ALIGNMENT))) uint32_t out[MAX_WORDS];

static void
say(const char *fmt, ...)
{
   char line[256];
   va_list ap;
   va_start(ap, fmt);
   vsnprintf(line, sizeof(line), fmt, ap);
   va_end(ap);
   WHBLogPrintf("%s", line);
   FILE *f = log_path[0] ? fopen(log_path, "a") : NULL;
   if (f) {
      fprintf(f, "%s\n", line);
      fclose(f);
   }
}

static void
result(const char *name, BOOL ok)
{
   tests++;
   failed += !ok;
   say("%s %s", ok ? "PASS" : "FAIL", name);
}

/* ---------- loading with libgfd ---------- */

static GX2ComputeShader *
load(const char *name, const void *gsh)
{
   const uint32_t count = GFDGetComputeShaderCount(gsh);
   const uint32_t header_size = count ? GFDGetComputeShaderHeaderSize(0, gsh) : 0;
   const uint32_t program_size = count ? GFDGetComputeShaderProgramSize(0, gsh) : 0;
   GX2ComputeShader *cs = header_size ? memalign(64, header_size) : NULL;
   void *program = program_size ? memalign(GX2_SHADER_PROGRAM_ALIGNMENT, program_size) : NULL;
   if (!cs || !program || !GFDGetComputeShader(cs, program, 0, gsh)) {
      say("  %s: could not load: %s", name, GFDGetLastErrorString());
      return NULL;
   }
   GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, cs->program, cs->size);

   say("  %s: %u shader(s), header %u bytes, program %u bytes, group %ux%ux%u, over64Mode %d, wavesPerSimd %u", name,
       (unsigned)count, (unsigned)header_size, (unsigned)program_size, (unsigned)cs->workGroupSizeX,
       (unsigned)cs->workGroupSizeY, (unsigned)cs->workGroupSizeZ, (int)cs->over64Mode, (unsigned)cs->wavesPerSimd);
   say("  %s: regs %08x %08x %08x %08x %08x %08x", name, (unsigned)cs->regs[0], (unsigned)cs->regs[1],
       (unsigned)cs->regs[2], (unsigned)cs->regs[3], (unsigned)cs->regs[4], (unsigned)cs->regs[5]);
   say("  %s: regs %08x %08x %08x %08x %08x %08x", name, (unsigned)cs->regs[6], (unsigned)cs->regs[7],
       (unsigned)cs->regs[8], (unsigned)cs->regs[9], (unsigned)cs->regs[10], (unsigned)cs->regs[11]);
   for (uint32_t i = 0; i < cs->uniformBlockCount; i++) {
      say("  %s: uniform block '%s' location %u size %u", name, cs->uniformBlocks[i].name,
          (unsigned)cs->uniformBlocks[i].offset, (unsigned)cs->uniformBlocks[i].size);
   }
   for (uint32_t i = 0; i < cs->uniformVarCount; i++) {
      say("  %s: uniform var '%s' offset %u (words), block %d", name, cs->uniformVars[i].name,
          (unsigned)cs->uniformVars[i].offset, (int)cs->uniformVars[i].block);
   }
   for (uint32_t i = 0; i < cs->samplerVarCount; i++) {
      say("  %s: sampler '%s' location %u", name, cs->samplerVars[i].name, (unsigned)cs->samplerVars[i].location);
   }
   for (uint32_t i = 0; i < cs->loopVarCount; i++) {
      say("  %s: loop var offset %u value %08x", name, (unsigned)cs->loopVars[i].offset, (unsigned)cs->loopVars[i].value);
   }
   return cs;
}

/* ---------- dispatch and check ---------- */

typedef struct
{
   uint32_t location; /* uniform block of the test, or nothing if data is NULL */
   const uint32_t *data;
   const GX2Texture *texture;
   const GX2Sampler *sampler;
   uint32_t unit;
} Bindings;

/* gx, gy, gz are the logical work group counts. binding is the one of the output buffer. */
static BOOL
dispatch(const char *name, const GX2ComputeShader *cs, uint32_t words, uint32_t binding, uint32_t gx, uint32_t gy,
         uint32_t gz, const Bindings *b)
{
   static __attribute__((aligned(GX2_DISPATCH_PARAMS_ALIGNMENT))) GX2DispatchParams params;
   static __attribute__((aligned(GX2_UNIFORM_BLOCK_ALIGNMENT))) uint32_t layout[16 * 8];

   for (uint32_t i = 0; i < words; i++) {
      out[i] = SENTINEL;
   }
   DCFlushRange(out, words * 4);

   memset(layout, 0, sizeof(layout));
   layout[binding * 8 + 1] = __builtin_bswap32(words);
   GX2Invalidate(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_UNIFORM_BLOCK, layout, sizeof(layout));

   /* a native work group has 64 work-items: larger groups take several */
   const uint32_t size = cs->workGroupSizeX * cs->workGroupSizeY * cs->workGroupSizeZ;
   const uint32_t waves = (size + GX2_MAX_COMPUTE_WORK_GROUP_SIZE - 1) / GX2_MAX_COMPUTE_WORK_GROUP_SIZE;
   params.groupCountX = gx * waves;
   params.groupCountY = gy;
   params.groupCountZ = gz;
   params.padding = 0;
   GX2Invalidate(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_TEXTURE, &params, sizeof(params));

   say("  %s: dispatch %u x %u x %u (native %u x %u x %u), %u words", name, (unsigned)gx, (unsigned)gy, (unsigned)gz,
       (unsigned)params.groupCountX, (unsigned)gy, (unsigned)gz, (unsigned)words);
   const OSTime start = OSGetTime();
   GX2SetShaderMode(GX2_SHADER_MODE_COMPUTE_SHADER);
   GX2SetShaderExportBuffer(out, words * 4);
   GX2SetComputeShader(cs);
   GX2SetComputeUniformBlock(15, sizeof(layout), layout);
   if (b && b->data) {
      GX2SetComputeUniformBlock(b->location, 256, b->data);
   }
   if (b && b->texture) {
      GX2SetComputeTexture(b->texture, b->unit);
      GX2SetComputeSampler(b->sampler, b->unit);
   }
   GX2DispatchCompute(&params);
   GX2Invalidate(GX2_INVALIDATE_MODE_EXPORT_BUFFER, out, words * 4);
   const BOOL done = GX2DrawDone();
   GX2SetShaderExportBuffer(NULL, 0);
   GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
   DCInvalidateRange(out, words * 4);
   say("  %s: GX2DrawDone %d after %u us", name, (int)done, (unsigned)OSTicksToMicroseconds(OSGetTime() - start));
   return done;
}

/* Exported words are little-endian. */
static BOOL
compare(const char *name, uint32_t words, uint32_t (*expected)(uint32_t))
{
   uint32_t right = 0, untouched = 0, first_bad = words;
   for (uint32_t i = 0; i < words; i++) {
      if (__builtin_bswap32(out[i]) == expected(i)) {
         right++;
      } else if (first_bad == words) {
         first_bad = i;
      }
      untouched += out[i] == SENTINEL;
   }
   say("  %s: %u of %u words right, %u never written", name, (unsigned)right, (unsigned)words, (unsigned)untouched);
   say("  %s: word 0 = %08x, word %u = %08x", name, (unsigned)__builtin_bswap32(out[0]), (unsigned)(words - 1),
       (unsigned)__builtin_bswap32(out[words - 1]));
   if (first_bad != words) {
      say("  %s: first wrong word %u: got %08x, expected %08x", name, (unsigned)first_bad,
          (unsigned)__builtin_bswap32(out[first_bad]), (unsigned)expected(first_bad));
   }
   return right == words;
}

static uint32_t factor, offset, loops;

static uint32_t expect_linear(uint32_t i) { return i * factor + offset; }
static uint32_t expect_small(uint32_t i) { return 0xA0000000u | ((i / 32) << 8) | (i % 32); }
static uint32_t expect_large(uint32_t i) { return 0xB0000000u | ((i / 32) << 8) | (i % 32); }

static uint32_t count_x, count_y, count_z;
static uint32_t
expect_counts(uint32_t i)
{
   const uint32_t group = i / 64, x = group % count_x, y = group / count_x % count_y, z = group / count_x / count_y;
   return (count_x << 28) | (count_y << 24) | (count_z << 20) | (z << 16) | (y << 12) | (x << 8) | (i % 64);
}

static uint32_t
expect_loop(uint32_t i)
{
   uint32_t acc = i;
   for (uint32_t k = 0; k < loops; k++) {
      acc = acc * 3 + k;
   }
   return acc;
}

static uint32_t expect_texture(uint32_t i)
{
   const uint32_t x = i % 16, y = i / 16;
   return (x << 24) | (y << 16) | ((x * 7 + y * 3) << 8) | 0xFF;
}

/* ---------- tests ---------- */

static __attribute__((aligned(GX2_UNIFORM_BLOCK_ALIGNMENT))) uint32_t uniforms[64];

static void
publish_uniforms(void)
{
   GX2Invalidate(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_UNIFORM_BLOCK, uniforms, sizeof(uniforms));
}

static void
test_loader_errors(const void *gsh)
{
   static __attribute__((aligned(64))) uint32_t junk[64];
   const BOOL none = GFDGetComputeShaderCount(junk) == 0;
   say("  loader: compute shaders in a buffer of zeros: %u", (unsigned)GFDGetComputeShaderCount(junk));

   GX2ComputeShader *cs = memalign(64, GFDGetComputeShaderHeaderSize(0, gsh));
   uint8_t *program = memalign(GX2_SHADER_PROGRAM_ALIGNMENT, GFDGetComputeShaderProgramSize(0, gsh) + 64);
   const BOOL refused = cs && program && !GFDGetComputeShader(cs, program + 64, 0, gsh);
   say("  loader: misaligned program: %s (%s)", refused ? "refused" : "ACCEPTED", GFDGetLastErrorString());
   result("GFD loader refuses bad input", none && refused);
}

static void
test_uniform_block(void)
{
   GX2ComputeShader *cs = load("block", block_gsh);
   const GX2UniformBlock *block = cs ? GX2GetComputeUniformBlock(cs, "Params") : NULL;
   const BOOL missing = cs && !GX2GetComputeUniformBlock(cs, "NoSuchBlock");
   BOOL ok = FALSE;
   if (block) {
      factor = 3, offset = 7;
      uniforms[0] = __builtin_bswap32(factor);
      uniforms[1] = __builtin_bswap32(offset);
      publish_uniforms();
      const Bindings b = { .location = block->offset, .data = uniforms };
      ok = dispatch("block", cs, 256, 0, 4, 1, 1, &b) && compare("block", 256, expect_linear);
   }
   result("uniform block found by GX2GetComputeUniformBlock", ok && missing);
}

static void
test_loose_uniforms(void)
{
   GX2ComputeShader *cs = load("loose", loose_gsh);
   const GX2UniformVar *f = cs ? GX2GetComputeUniformVar(cs, "factor") : NULL;
   const GX2UniformVar *o = cs ? GX2GetComputeUniformVar(cs, "offset") : NULL;
   const BOOL missing = cs && !GX2GetComputeUniformVar(cs, "nosuchvar");
   BOOL ok = FALSE;
   if (f && o && f->offset < 64 && o->offset < 64) {
      factor = 11, offset = 1000;
      memset(uniforms, 0, sizeof(uniforms));
      uniforms[f->offset] = __builtin_bswap32(factor);
      uniforms[o->offset] = __builtin_bswap32(offset);
      publish_uniforms();
      const Bindings b = { .location = 0, .data = uniforms };
      ok = dispatch("loose", cs, 256, 0, 4, 1, 1, &b) && compare("loose", 256, expect_linear);
   }
   result("loose uniforms found by GX2GetComputeUniformVar", ok && missing);
}

static void
test_group_sizes(void)
{
   GX2ComputeShader *cs = load("small", small_gsh);
   result("8x4 work groups, 2D dispatch",
          cs && dispatch("small", cs, 384, 0, 4, 3, 1, NULL) && compare("small", 384, expect_small));
   cs = load("large", large_gsh);
   result("16x16 work groups (larger than 64)",
          cs && dispatch("large", cs, 1024, 0, 2, 2, 1, NULL) && compare("large", 1024, expect_large));
}

/* Two dispatches from the same GX2DispatchParams address: the second must not see the counts of the first. */
static void
test_counts(void)
{
   GX2ComputeShader *cs = load("counts", counts_gsh);
   count_x = 3, count_y = 2, count_z = 2;
   result("3D dispatch and gl_NumWorkGroups",
          cs && dispatch("counts", cs, 768, 0, 3, 2, 2, NULL) && compare("counts", 768, expect_counts));
   count_x = 2, count_y = 3, count_z = 1;
   result("new counts in the same GX2DispatchParams",
          cs && dispatch("counts2", cs, 384, 0, 2, 3, 1, NULL) && compare("counts2", 384, expect_counts));
}

static void
test_loop(void)
{
   GX2ComputeShader *cs = load("loop", loop_gsh);
   const GX2UniformBlock *block = cs ? GX2GetComputeUniformBlock(cs, "Params") : NULL;
   BOOL ok = FALSE;
   if (block) {
      loops = 20;
      uniforms[0] = __builtin_bswap32(loops);
      publish_uniforms();
      const Bindings b = { .location = block->offset, .data = uniforms };
      ok = dispatch("loop", cs, 256, 0, 4, 1, 1, &b) && compare("loop", 256, expect_loop);
   }
   result("loop with a run time length (loop constants)", ok);
}

static void
test_texture(void)
{
   static GX2Texture tex;
   static GX2Sampler sampler;
   tex.surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
   tex.surface.width = 16;
   tex.surface.height = 16;
   tex.surface.depth = 1;
   tex.surface.mipLevels = 1;
   tex.surface.format = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
   tex.surface.use = GX2_SURFACE_USE_TEXTURE;
   tex.surface.tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
   tex.viewNumMips = 1;
   tex.viewNumSlices = 1;
   tex.compMap = 0x00010203;
   GX2CalcSurfaceSizeAndAlignment(&tex.surface);
   tex.surface.image = memalign(tex.surface.alignment, tex.surface.imageSize);
   GX2InitTextureRegs(&tex);
   GX2InitSampler(&sampler, GX2_TEX_CLAMP_MODE_CLAMP, GX2_TEX_XY_FILTER_MODE_POINT);

   GX2ComputeShader *cs = tex.surface.image ? load("tex", tex_gsh) : NULL;
   BOOL ok = FALSE;
   if (cs && cs->samplerVarCount == 1) {
      uint32_t *texels = tex.surface.image;
      for (uint32_t y = 0; y < 16; y++) {
         for (uint32_t x = 0; x < 16; x++) {
            texels[y * tex.surface.pitch + x] = expect_texture(y * 16 + x);
         }
      }
      GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE, tex.surface.image, tex.surface.imageSize);
      const Bindings b = { .texture = &tex, .sampler = &sampler, .unit = cs->samplerVars[0].location };
      ok = dispatch("tex", cs, 256, 1, 4, 1, 1, &b) && compare("tex", 256, expect_texture);
   }
   result("texture and sampler", ok);
}

/* Last, because it was never run before: program == NULL, the code is in gx2rBuffer. */
static void
test_gx2r_program(void)
{
   GX2ComputeShader *cs = load("gx2r", block_gsh);
   const GX2UniformBlock *block = cs ? GX2GetComputeUniformBlock(cs, "Params") : NULL;
   BOOL ok = FALSE;
   if (block) {
      cs->gx2rBuffer.flags = GX2R_RESOURCE_BIND_SHADER_PROGRAM | GX2R_RESOURCE_USAGE_CPU_READ |
                             GX2R_RESOURCE_USAGE_CPU_WRITE | GX2R_RESOURCE_USAGE_GPU_READ;
      cs->gx2rBuffer.elemSize = cs->size;
      cs->gx2rBuffer.elemCount = 1;
      cs->gx2rBuffer.buffer = NULL;
      if (GX2RCreateBuffer(&cs->gx2rBuffer)) {
         void *code = GX2RLockBufferEx(&cs->gx2rBuffer, 0);
         memcpy(code, cs->program, cs->size);
         GX2RUnlockBufferEx(&cs->gx2rBuffer, 0);
         GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, code, cs->size);
         memset(cs->program, 0, cs->size); /* so that only the buffer has the code */
         cs->program = NULL;
         factor = 5, offset = 9;
         uniforms[0] = __builtin_bswap32(factor);
         uniforms[1] = __builtin_bswap32(offset);
         publish_uniforms();
         const Bindings b = { .location = block->offset, .data = uniforms };
         ok = dispatch("gx2r", cs, 256, 0, 4, 1, 1, &b) && compare("gx2r", 256, expect_linear);
      }
   }
   result("shader program in gx2rBuffer", ok);
}

int
main(void)
{
   WHBProcInit();
   WHBLogUdpInit();
   if (WHBMountSdCard()) {
      snprintf(log_path, sizeof(log_path), "%s/wut_compute_check.txt", WHBGetSdCardMountPath());
      remove(log_path);
   }
   say("wut_compute_check");
   say("build: %s", BUILD_INFO);
   say("GX2ComputeShader is %u bytes, GX2DispatchParams %u", (unsigned)sizeof(GX2ComputeShader),
       (unsigned)sizeof(GX2DispatchParams));
   WHBGfxInit();

   GX2ContextState *compute = memalign(GX2_CONTEXT_STATE_ALIGNMENT, sizeof(GX2ContextState));
   GX2SetupContextStateEx(compute, TRUE);
   GX2SetContextState(compute);

   test_loader_errors(block_gsh);
   test_uniform_block();
   test_loose_uniforms();
   test_group_sizes();
   test_counts();
   test_loop();
   test_texture();
   test_gx2r_program();
   say("%d tests, %d failed", tests, failed);

   const float red = failed ? 0.6f : 0.0f, green = failed ? 0.0f : 0.5f;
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
