/* Copyright (c) 2026 n3kosempai
 * SPDX-License-Identifier: Zlib
 *
 * Smallest compute sample with wut: load a .gsh with libgfd, dispatch, read the shader export buffer back.
 * The screens turn green if every word is right, red otherwise. The result also goes to sd:/wut_compute.txt. */
#include <coreinit/cache.h>
#include <gfd.h>
#include <gx2/clear.h>
#include <gx2/draw.h>
#include <gx2/event.h>
#include <gx2/mem.h>
#include <gx2/shaders.h>
#include <gx2/state.h>
#include <whb/gfx.h>
#include <whb/proc.h>
#include <whb/sdcard.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>

#include "fill_gsh.h"

#define GROUPS 4
#define WORDS (GROUPS * GX2_MAX_COMPUTE_WORK_GROUP_SIZE)
#define FACTOR 3u
#define OFFSET 7u

/* Uniform block 15 belongs to the compiler: for each of 16 bindings, the range of the export buffer and the image
 * dimensions, as 8 little-endian words. Here only binding 0 is used: WORDS words from the start of the buffer. */
#define LAYOUT_WORDS (16 * 8)

static GX2ComputeShader *
load_shader(const void *gsh)
{
   if (GFDGetComputeShaderCount(gsh) < 1) {
      return NULL;
   }

   GX2ComputeShader *shader = memalign(64, GFDGetComputeShaderHeaderSize(0, gsh));
   void *program = memalign(GX2_SHADER_PROGRAM_ALIGNMENT, GFDGetComputeShaderProgramSize(0, gsh));
   if (!shader || !program || !GFDGetComputeShader(shader, program, 0, gsh)) {
      return NULL;
   }

   GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, shader->program, shader->size);
   return shader;
}

/* Returns the number of right words. */
static uint32_t
run(const GX2ComputeShader *shader)
{
   static __attribute__((aligned(GX2_EXPORT_BUFFER_ALIGNMENT))) uint32_t out[WORDS];
   static __attribute__((aligned(GX2_DISPATCH_PARAMS_ALIGNMENT))) GX2DispatchParams dispatch;
   static __attribute__((aligned(GX2_UNIFORM_BLOCK_ALIGNMENT))) uint32_t params[64];
   static __attribute__((aligned(GX2_UNIFORM_BLOCK_ALIGNMENT))) uint32_t layout[LAYOUT_WORDS];

   memset(out, 0xFF, sizeof(out));
   DCFlushRange(out, sizeof(out));

   params[0] = __builtin_bswap32(FACTOR);
   params[1] = __builtin_bswap32(OFFSET);
   layout[1] = __builtin_bswap32(WORDS);
   GX2Invalidate(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_UNIFORM_BLOCK, params, sizeof(params));
   GX2Invalidate(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_UNIFORM_BLOCK, layout, sizeof(layout));

   dispatch.groupCountX = GROUPS;
   dispatch.groupCountY = 1;
   dispatch.groupCountZ = 1;
   GX2Invalidate(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_TEXTURE, &dispatch, sizeof(dispatch));

   GX2SetShaderMode(GX2_SHADER_MODE_COMPUTE_SHADER);
   GX2SetShaderExportBuffer(out, sizeof(out));
   GX2SetComputeShader(shader);
   GX2SetComputeUniformBlock(0, sizeof(params), params);
   GX2SetComputeUniformBlock(15, sizeof(layout), layout);
   GX2DispatchCompute(&dispatch);
   GX2Invalidate(GX2_INVALIDATE_MODE_EXPORT_BUFFER, out, sizeof(out));
   GX2DrawDone();
   GX2SetShaderExportBuffer(NULL, 0);
   GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
   DCInvalidateRange(out, sizeof(out));

   uint32_t right = 0;
   for (uint32_t i = 0; i < WORDS; i++) {
      right += __builtin_bswap32(out[i]) == i * FACTOR + OFFSET;
   }
   return right;
}

int
main(void)
{
   WHBProcInit();
   WHBGfxInit();

   /* compute gets its own context state, so the graphics one is left as it was */
   GX2ContextState *compute = memalign(GX2_CONTEXT_STATE_ALIGNMENT, sizeof(GX2ContextState));
   GX2SetupContextStateEx(compute, TRUE);
   GX2SetContextState(compute);

   GX2ComputeShader *shader = load_shader(fill_gsh);
   uint32_t right = shader ? run(shader) : 0;

   if (WHBMountSdCard()) {
      char path[512];
      snprintf(path, sizeof(path), "%s/wut_compute.txt", WHBGetSdCardMountPath());
      FILE *f = fopen(path, "w");
      if (f) {
         fprintf(f, "%s: %u of %u words right%s\n", right == WORDS ? "PASS" : "FAIL", (unsigned)right,
                 (unsigned)WORDS, shader ? "" : " (the shader did not load)");
         fclose(f);
      }
      WHBUnmountSdCard();
   }

   const float red = right == WORDS ? 0.0f : 0.6f;
   const float green = right == WORDS ? 0.5f : 0.0f;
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
   WHBProcShutdown();
   return 0;
}
