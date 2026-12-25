/* GX2 compute declarations that devkitPro's wut does not have. The symbols are exported by wut's libwut.a.
 *
 * Adapted from the wut fork github.com/lousyphreak/wut (include/gx2/{shaders,draw,texture,enum}.h), which is under the zlib
 * license: Copyright (c) 2015-present devkitPro, wut Authors. This is an ALTERED version: only the compute parts are kept. */
#pragma once
#include <gx2/shaders.h>
#include <gx2/texture.h>
#include <gx2/sampler.h>
#include <gx2r/buffer.h>
#include <wut.h>

#define GX2_DISPATCH_PARAMS_ALIGNMENT 0x100
#define GX2_EXPORT_BUFFER_ALIGNMENT   0x100

typedef struct GX2DispatchParams { uint32_t groupCountX, groupCountY, groupCountZ, padding; } GX2DispatchParams;
WUT_CHECK_SIZE(GX2DispatchParams, 0x10);

typedef struct GX2ComputeShader {
    uint32_t regs[12];
    uint32_t size;
    void *program;
    uint32_t uniformBlockCount; GX2UniformBlock *uniformBlocks;
    uint32_t uniformVarCount;   GX2UniformVar *uniformVars;
    uint32_t initialValueCount; GX2UniformInitialValue *initialValues;
    uint32_t loopVarCount;      GX2LoopVar *loopVars;
    uint32_t samplerVarCount;   GX2SamplerVar *samplerVars;
    uint32_t workGroupSizeX, workGroupSizeY, workGroupSizeZ;
    BOOL over64Mode;
    uint32_t wavesPerSimd;
    GX2RBuffer gx2rBuffer;
} GX2ComputeShader;
WUT_CHECK_OFFSET(GX2ComputeShader, 0x34, program);
WUT_CHECK_OFFSET(GX2ComputeShader, 0x60, workGroupSizeX);
WUT_CHECK_SIZE(GX2ComputeShader, 0x84);

void GX2SetComputeShader(const GX2ComputeShader *shader);
void GX2SetComputeUniformBlock(uint32_t location, uint32_t size, const void *data);
void GX2SetComputeTexture(const GX2Texture *texture, uint32_t unit);
void GX2SetComputeSampler(const GX2Sampler *sampler, uint32_t id);
/* One region shared by all the writable buffers of all stages. Address and size aligned; size 0 disables it. */
void GX2SetShaderExportBuffer(void *buffer, uint32_t size);
/* 'params' is read by the GPU: flush it from the CPU cache and keep it until the dispatch is done. */
void GX2DispatchCompute(GX2DispatchParams *params);
