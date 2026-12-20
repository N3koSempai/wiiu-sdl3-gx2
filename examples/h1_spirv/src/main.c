/* h1_spirv: prueba de H1 en hardware. Los shaders vienen de la cadena
 * GLSL450 (convención SDL_gpu) -> SPIR-V -> SPIRV-Cross -> CafeGLSL -> .gsh (modo BLOCK).
 * Tres triángulos, fondo gris, de izquierda a derecha. Todos usan un mat4 (std140) en el vértice
 * y un vec4 en el fragmento, subidos con bytes invertidos por palabra y location = offset del shader.
 *   A) mvp = traslación, tinte blanco: triángulo derecho (punta arriba), rojo abajo-izq., verde
 *      abajo-der., azul arriba.
 *   B) mvp = traslación * rotación +90° (antihoraria), tinte blanco. Esperado: la punta azul apunta
 *      a la IZQUIERDA y el rojo queda abajo-derecha... ver notas: si el mat4 estuviera transpuesto,
 *      la punta azul apuntaría a la DERECHA.
 *   C) como A pero con tinte (1,0,1,1): rojo+azul, sin verde.
 */
#include <math.h>
#include <stdint.h>
#include <string.h>

#include <coreinit/memdefaultheap.h>
#include <gx2/draw.h>
#include <gx2/mem.h>
#include <gx2/shaders.h>
#include <whb/gfx.h>
#include <whb/log.h>
#include <whb/log_udp.h>
#include <whb/proc.h>

#include "shaders_gsh.h"

static const float kVertices[] = {
    -0.22f, -0.5f, 1.0f, 0.0f, 0.0f,
     0.22f, -0.5f, 0.0f, 1.0f, 0.0f,
     0.00f,  0.5f, 0.0f, 0.0f, 1.0f,
};

static WHBGfxShaderGroup sGroup;
static float *sVertexBuf;
static uint32_t sVsOffset, sPsOffset;
static uint32_t *sMvp[3]; /* 64 bytes cada uno, ya invertidos */
static uint32_t *sTint[3]; /* 16 bytes cada uno, ya invertidos */

static void *alloc_aligned(uint32_t size, int32_t align)
{
    void *p = MEMAllocFromDefaultHeapEx(size, align);
    if (p) {
        memset(p, 0, size);
    }
    return p;
}

/* Copia n floats a destino invirtiendo los bytes de cada palabra de 32 bits. */
static void put_swapped(uint32_t *dst, const float *src, int n)
{
    for (int i = 0; i < n; i++) {
        uint32_t w;
        memcpy(&w, &src[i], sizeof(w));
        dst[i] = __builtin_bswap32(w);
    }
    GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_UNIFORM_BLOCK),
                  dst, 256);
}

/* mat4 column-major (std140): rotación Z de `deg` grados + traslación (tx,0). */
static void make_mvp(float m[16], float deg, float tx)
{
    float r = deg * 3.14159265f / 180.0f;
    float c = cosf(r), s = sinf(r);
    memset(m, 0, 16 * sizeof(float));
    m[0] = c;   m[1] = s;           /* columna 0 */
    m[4] = -s;  m[5] = c;           /* columna 1 */
    m[10] = 1.0f;                   /* columna 2 */
    m[12] = tx; m[15] = 1.0f;       /* columna 3 */
}

static BOOL setup(void)
{
    if (!WHBGfxLoadGFDShaderGroup(&sGroup, 0, shaders_gsh)) {
        WHBLogPrintf("fallo: WHBGfxLoadGFDShaderGroup");
        return FALSE;
    }
    if (!WHBGfxInitShaderAttribute(&sGroup, "inPos", 0, 0, GX2_ATTRIB_FORMAT_FLOAT_32_32) ||
        !WHBGfxInitShaderAttribute(&sGroup, "inColor", 0, 8, GX2_ATTRIB_FORMAT_FLOAT_32_32_32) ||
        !WHBGfxInitFetchShader(&sGroup)) {
        WHBLogPrintf("fallo: atributos o fetch shader");
        return FALSE;
    }
    if (sGroup.vertexShader->uniformBlockCount < 1 || sGroup.pixelShader->uniformBlockCount < 1) {
        WHBLogPrintf("fallo: faltan uniform blocks (vs=%u ps=%u)",
                     (unsigned)sGroup.vertexShader->uniformBlockCount,
                     (unsigned)sGroup.pixelShader->uniformBlockCount);
        return FALSE;
    }
    sVsOffset = sGroup.vertexShader->uniformBlocks[0].offset;
    sPsOffset = sGroup.pixelShader->uniformBlocks[0].offset;
    WHBLogPrintf("vs block '%s' offset=%u size=%u", sGroup.vertexShader->uniformBlocks[0].name,
                 (unsigned)sVsOffset, (unsigned)sGroup.vertexShader->uniformBlocks[0].size);
    WHBLogPrintf("ps block '%s' offset=%u size=%u", sGroup.pixelShader->uniformBlocks[0].name,
                 (unsigned)sPsOffset, (unsigned)sGroup.pixelShader->uniformBlocks[0].size);

    sVertexBuf = alloc_aligned(sizeof(kVertices), GX2_VERTEX_BUFFER_ALIGNMENT);
    for (int i = 0; i < 3; i++) {
        sMvp[i] = alloc_aligned(256, GX2_UNIFORM_BLOCK_ALIGNMENT);
        sTint[i] = alloc_aligned(256, GX2_UNIFORM_BLOCK_ALIGNMENT);
        if (!sMvp[i] || !sTint[i]) {
            return FALSE;
        }
    }
    if (!sVertexBuf) {
        return FALSE;
    }
    memcpy(sVertexBuf, kVertices, sizeof(kVertices));
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, sVertexBuf, sizeof(kVertices));

    float m[16];
    const float white[4] = {1, 1, 1, 1};
    const float magenta[4] = {1, 0, 1, 1};
    make_mvp(m, 0.0f, -0.6f);  put_swapped(sMvp[0], m, 16); put_swapped(sTint[0], white, 4);
    make_mvp(m, 90.0f, 0.0f);  put_swapped(sMvp[1], m, 16); put_swapped(sTint[1], white, 4);
    make_mvp(m, 0.0f, 0.6f);   put_swapped(sMvp[2], m, 16); put_swapped(sTint[2], magenta, 4);
    return TRUE;
}

static void draw_scene(void)
{
    WHBGfxClearColor(0.25f, 0.25f, 0.25f, 1.0f);
#ifndef H1_NO_MODE
    GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
#endif

    GX2SetFetchShader(&sGroup.fetchShader);
    GX2SetVertexShader(sGroup.vertexShader);
    GX2SetPixelShader(sGroup.pixelShader);
    GX2SetAttribBuffer(0, sizeof(kVertices), 5 * sizeof(float), sVertexBuf);

    for (int i = 0; i < 3; i++) {
        GX2SetVertexUniformBlock(sVsOffset, 64, sMvp[i]);
        GX2SetPixelUniformBlock(sPsOffset, 16, sTint[i]);
        GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 3, 0, 1);
    }
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    WHBProcInit();
    WHBLogUdpInit();
    WHBGfxInit();

    BOOL ok = setup();

    while (WHBProcIsRunning()) {
        WHBGfxBeginRender();

        WHBGfxBeginRenderTV();
        if (ok) {
            draw_scene();
        } else {
            WHBGfxClearColor(0.6f, 0.0f, 0.0f, 1.0f);
        }
        WHBGfxFinishRenderTV();

        WHBGfxBeginRenderDRC();
        if (ok) {
            draw_scene();
        } else {
            WHBGfxClearColor(0.6f, 0.0f, 0.0f, 1.0f);
        }
        WHBGfxFinishRenderDRC();

        WHBGfxFinishRender();
    }

    WHBGfxShutdown();
    WHBProcShutdown();
    return 0;
}
