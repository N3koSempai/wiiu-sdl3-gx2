/* Driver SDL_gpu -> GX2 (Wii U). Código propio del proyecto, fuera del árbol de SDL (ver docs/FASE2_PLAN.md, D-19).
 * Se enlaza junto a libSDL3.a (compilada con SDL_GPU_PRIVATE): define el símbolo PrivateGPUDriver.
 * Modelo: GX2 encola comandos al instante, así que un SDL_GPUCommandBuffer es un contexto fino de estado y no una grabación. */
#ifndef GX2DRV_H
#define GX2DRV_H

#include "SDL_internal.h"
#include "gpu/SDL_sysgpu.h"
#include "video/SDL_sysvideo.h"
#include "video/wiiu/SDL_wiiuvideo.h"
#include "video/wiiu/SDL_wiiu_gfx_heap.h"

#include <coreinit/memdefaultheap.h>
#include <coreinit/cache.h>
#include <coreinit/time.h>
#include <gx2/draw.h>
#include <gx2/event.h>
#include <gx2/mem.h>
#include <gx2/registers.h>
#include <gx2/sampler.h>
#include <gx2/shaders.h>
#include <gx2/state.h>
#include <gx2/surface.h>
#include <gx2/texture.h>
#include <gx2/clear.h>
#include <gx2/context.h>
#include <gx2/display.h>
#include <gx2/swap.h>
#include <gx2/utils.h>
#include <gx2/enum.h>
#include <gfd.h>

#define GX2D_MAX_STAGE_UBO   MAX_UNIFORM_BUFFERS_PER_STAGE
#define GX2D_MAX_SAMPLERS    MAX_TEXTURE_SAMPLERS_PER_STAGE
#define GX2D_UBO_REGIONS     3
#define GX2D_UBO_REGION_SIZE (8 * 1024 * 1024)   /* 8 MiB: ~16000 pushes de 256 B por frame sin esperar a la GPU */
#define GX2D_MAX_CMDBUFS     8
#define GX2D_MAX_WINDOWS     2

/* Explicit "not supported" message: never a hang (work plan, phase 2, item 8). */
#define GX2D_UNSUPPORTED(what) SDL_SetError("SDL_gpu/GX2: not supported: %s", what)
#define GX2D_UNSUPPORTED_LOG(what)                                               \
    do {                                                                         \
        SDL_SetError("SDL_gpu/GX2: not supported: %s", what);                     \
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: not supported: %s", what); \
    } while (0)

/* Once the foreground is released (HOME menu) or ProcUI is shut down (the HOME menu is closing the app), the GPU is no longer ours:
 * GX2 calls that flush, wait for the GPU or invalidate caches may never return, and the application would not be able to leave.
 * The app can still reach the driver at that point (the last frame after SDL_EVENT_QUIT, SDL_WaitForGPUIdle, SDL_DestroyGPUDevice),
 * so the driver turns these calls into no-ops while the foreground is not held. */
static SDL_VideoData *g_gx2d_vdata;

static SDL_INLINE bool GX2D_GpuUsable(void)
{
    return g_gx2d_vdata && g_gx2d_vdata->has_foreground;
}

static SDL_INLINE void GX2D_DrawDone(void)
{
    if (GX2D_GpuUsable()) {
        GX2DrawDone();
    }
}

static SDL_INLINE void GX2D_Flush(void)
{
    if (GX2D_GpuUsable()) {
        GX2Flush();
    }
}

static SDL_INLINE void GX2D_WaitTimeStamp(OSTime ts)
{
    if (GX2D_GpuUsable()) {
        GX2WaitTimeStamp(ts);
    }
}

static SDL_INLINE void GX2D_Invalidate(GX2InvalidateMode mode, void *ptr, uint32_t size)
{
    if (GX2D_GpuUsable()) {
        GX2Invalidate(mode, ptr, size);
    }
}

typedef struct GX2DRenderer GX2DRenderer;
typedef struct GX2DCommandBuffer GX2DCommandBuffer;

/* ---------- recursos ---------- */

typedef struct GX2DBuffer
{
    void *data;               /* MEM2, alineada 0x100 */
    Uint32 size;
    SDL_GPUBufferUsageFlags usage;
    Uint32 bound_epoch;       /* submit (epoch) que lo usó por última vez: la CPU no lo escribe hasta que retire */
} GX2DBuffer;

typedef struct GX2DTransferBuffer
{
    void *data;               /* MEM2 */
    Uint32 size;
    SDL_GPUTransferBufferUsage usage;
} GX2DTransferBuffer;

typedef struct GX2DTexture
{
    TextureCommonHeader common;   /* DEBE ser el primer campo */
    GX2DRenderer *r;
    GX2Surface surface;           /* siempre es el primer campo útil de color/depth */
    GX2Texture tex;               /* vista para muestrear */
    GX2ColorBuffer color;         /* válido si usage & COLOR_TARGET */
    GX2DepthBuffer depth;         /* válido si usage & DEPTH_STENCIL_TARGET */
    bool is_color_rt, is_depth_rt;
    bool in_mem1;
    bool lost;                    /* MEM1 liberada por pérdida de primer plano */
    bool is_swapchain;            /* envuelve el color buffer de una salida: no se libera */
    int bytes_swap;               /* 0, 2 o 4: byteswap por componente al subir/bajar */
    Uint32 layers;                /* layer_count (array/cubo) o profundidad (3D) */
    struct GX2DTexture *next_rt;  /* lista de RT en MEM1 (para el listener de HOME) */
} GX2DTexture;

typedef struct GX2DSampler
{
    GX2Sampler s;
} GX2DSampler;

typedef struct GX2DShader
{
    SDL_GPUShaderStage stage;
    GX2VertexShader *vs;
    GX2PixelShader *ps;
    void *program;
    Uint32 num_samplers, num_uniform_buffers;
    Uint32 refs;               /* 1 del dueño (SDL_GPUShader) + 1 por cada pipeline que lo usa */
} GX2DShader;

typedef struct GX2DPipeline
{
    GraphicsPipelineCommonHeader common;   /* DEBE ser el primer campo */
    GX2DShader *vs, *fs;
    GX2FetchShader fetch;
    void *fetch_mem;
    Uint32 vb_pitch[MAX_VERTEX_BUFFERS];
    bool vb_instance[MAX_VERTEX_BUFFERS];
    Uint32 num_vb;
    GX2PrimitiveMode prim;
    SDL_GPURasterizerState rast;
    SDL_GPUDepthStencilState ds;
    SDL_GPUColorTargetBlendState blend[MAX_COLOR_TARGET_BINDINGS];
    Uint32 num_color_targets;
    bool has_depth;
    bool flip_winding;
    float point_size;
} GX2DPipeline;

typedef struct GX2DFence
{
    OSTime ts;
    int refcount;
} GX2DFence;

/* ---------- command buffer ---------- */

typedef struct GX2DUniformSlot
{
    void *ptr;       /* dentro del anillo, ya con byteswap */
    Uint32 size;
    bool dirty;
} GX2DUniformSlot;

typedef struct GX2DDownload
{
    GX2Surface *staging;       /* superficie lineal a la que la GPU copió */
    void *staging_img;
    GX2DTransferBuffer *tb;
    Uint32 tb_offset, w, h, bpp, rows_per_layer, row_pixels, bytes_swap;
    Uint32 ox, oy;             /* origen del recorte dentro de la superficie lineal (píxeles o bloques) */
    bool is_buffer;
    const void *src_buf;
    Uint32 size;
} GX2DDownload;

struct GX2DCommandBuffer
{
    CommandBufferCommonHeader common;   /* DEBE ser el primer campo */
    GX2DRenderer *r;
    bool used;
    GX2DPipeline *pipeline;
    GX2DBuffer *vbuf[MAX_VERTEX_BUFFERS];
    Uint32 voffset[MAX_VERTEX_BUFFERS];
    bool vb_dirty;
    Uint32 first_instance;   /* instancia base emulada: se desplazan los buffers por instancia */
    GX2DBuffer *ibuf;
    Uint32 ioffset;
    SDL_GPUIndexElementSize isize;
    SDL_GPUTextureSamplerBinding vsamp[GX2D_MAX_SAMPLERS], fsamp[GX2D_MAX_SAMPLERS];
    bool vsamp_dirty, fsamp_dirty;
    GX2DUniformSlot vubo[GX2D_MAX_STAGE_UBO], fubo[GX2D_MAX_STAGE_UBO];
    Uint32 rt_w, rt_h;
    Uint32 present_mask;               /* ventanas cuyo swapchain se adquirió en este cb */
    SDL_GPUTexture *swap_tex[GX2D_MAX_WINDOWS];
    float blend_const[4];
    Uint8 stencil_ref;
    Uint32 num_downloads;
    GX2DDownload *downloads;
    Uint32 download_cap;
    GX2DTexture *used_tex[32];
    Uint32 num_used_tex;
};

/* ---------- ventana / swapchain ---------- */

typedef struct GX2DWindow
{
    SDL_Window *window;
    int output;                 /* WIIU_OUTPUT_TV / WIIU_OUTPUT_DRC */
    bool mirror_to_drc;         /* target "both": la TV se copia escalada al GamePad */
    GX2DTexture *swap;          /* envuelve outputs[output].color_buffer */
    SDL_GPUPresentMode present_mode;
    bool presented;
} GX2DWindow;

typedef struct GX2DDeferred
{
    void (*fn)(GX2DRenderer *, void *);
    void *arg;
    OSTime ts;
} GX2DDeferred;

struct GX2DRenderer
{
    SDL_VideoDevice *vdev;
    SDL_VideoData *vdata;
    SDL_PropertiesID props;
    GX2DWindow windows[GX2D_MAX_WINDOWS];
    Uint32 num_windows;
    GX2DCommandBuffer cmdbufs[GX2D_MAX_CMDBUFS];
    GX2ContextState *ctx;       /* contexto usado para todos los pases (el de la salida TV) */

    /* anillo de uniforms (3 regiones, una por frame en vuelo) */
    void *ubo_ring;
    Uint32 ubo_region, ubo_off;
    int ubo_mode;   /* 0 = GX2Invalidate por push (para Cemu), 1 = por región, 2 = por región + DCZeroRange (defecto). Hint SDL_GPU_GX2_UBO_INVALIDATE = perpush|region|region_dcz */
    bool ubo_perpush_inval;   /* hint SDL_GPU_GX2_UBO_INVALIDATE: "region" = invalida una vez por región; otro/ausente = GX2Invalidate en cada push (defecto) */
    OSTime ubo_ts[GX2D_UBO_REGIONS];

    GX2DDeferred *deferred;
    Uint32 num_deferred, deferred_cap;
    GX2DTexture *mem1_list;
    Uint32 submit_epoch;
    OSTime epoch_ts[256];
    bool listener_added;
    Uint32 frames_in_flight;
    int mem1_policy;            /* 0 auto, 1 forzar MEM1, 2 forzar MEM2 (hint SDL_GPU_GX2_RT_MEMORY) */
    float point_size;
    SDL_GPUShader *blit_vs[4], *blit_fs[4];   /* shaders internos de Blit/GenerateMipmaps por tipo de fuente: 2D, array, 3D, cubo (creación diferida) */
    SDL_GPUGraphicsPipeline *blit_pipe[4];
};

/* gx2_device.c */
void GX2D_Defer(GX2DRenderer *r, void (*fn)(GX2DRenderer *, void *), void *arg);
void GX2D_CollectDeferred(GX2DRenderer *r);
void *GX2D_Alloc(Uint32 size, Uint32 align);
void GX2D_Free(void *p);
void GX2D_RingReset(GX2DRenderer *r);
void GX2D_WaitEpoch(GX2DRenderer *r, Uint32 epoch);
void GX2D_RingInvalidateRegion(GX2DRenderer *r);
void *GX2D_RingAlloc(GX2DRenderer *r, Uint32 size);

/* gx2_resource.c */
void GX2D_QueueDownload(GX2DCommandBuffer *cb, const GX2DDownload *d);
void GX2D_TextureTouched(GX2DCommandBuffer *cb, GX2DTexture *t);
bool GX2D_FormatInfo(SDL_GPUTextureFormat f, GX2SurfaceFormat *out, bool *is_depth, Uint32 *bpp_or_blockbytes,
                     bool *compressed, int *bytes_swap, uint32_t *comp, bool *srgb);
void GX2D_Mem1Lost(GX2DRenderer *r, bool acquired);
GX2DTexture *GX2D_WrapSwapchain(GX2DRenderer *r, WIIU_Output *out);

#endif
