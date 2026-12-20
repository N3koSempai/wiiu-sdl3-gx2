/* h0.h: utilidades compartidas por las pruebas de la Fase 0 (header único, todo static).
 *  - memoria alineada, uniform blocks con bytes invertidos (V-5), matrices
 *  - shader "flat" (vértice: pos+color, mvp en UBO; fragmento: tint en UBO)
 *  - texto en pantalla dibujado como quads de colores con ese mismo shader, para mostrar
 *    resultados sin depender de texturas.
 */
#pragma once

#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <coreinit/cache.h>
#include <coreinit/memdefaultheap.h>
#include <coreinit/time.h>
#include <gx2/clear.h>
#include <gx2/draw.h>
#include <gx2/event.h>
#include <gx2/mem.h>
#include <gx2/registers.h>
#include <gx2/sampler.h>
#include <gx2/shaders.h>
#include <gx2/state.h>
#include <gx2/surface.h>
#include <gx2/texture.h>
#include <gx2/utils.h>
#include <whb/gfx.h>
#include <whb/log.h>
#include <whb/log_udp.h>
#include <whb/proc.h>

#include "flat_gsh.h"

/* ---------- memoria y uniforms ---------- */

/* Reserva memoria a cero. IMPORTANTE (visto en hardware real): el memset deja líneas de caché de la CPU
 * "sucias"; si luego la GPU escribe esa memoria (GX2CopySurface, render targets) y la CPU escribe de vuelta
 * esas líneas más tarde, aparecen cajas negras de 32 bytes. Por eso se vuelca la caché aquí mismo. */
static void *h0_alloc(uint32_t size, int32_t align)
{
    void *p = MEMAllocFromDefaultHeapEx(size, align);
    if (p) {
        memset(p, 0, size);
        DCFlushRange(p, size);
    }
    return p;
}

/* Copia n floats invirtiendo los bytes de cada palabra de 32 bits (ver DECISIONES V-5). */
static void h0_put_swapped(void *dst, const float *src, int n)
{
    uint32_t *d = (uint32_t *)dst;
    for (int i = 0; i < n; i++) {
        uint32_t w;
        memcpy(&w, &src[i], sizeof(w));
        d[i] = __builtin_bswap32(w);
    }
}

static void h0_invalidate_uniforms(void *p, uint32_t size)
{
    GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_UNIFORM_BLOCK), p, size);
}

/* mat4 column-major: M = T * R(z) * S */
static void h0_mvp(float m[16], float sx, float sy, float rot_deg, float tx, float ty)
{
    float r = rot_deg * 3.14159265f / 180.0f;
    float c = cosf(r), s = sinf(r);
    memset(m, 0, 16 * sizeof(float));
    m[0] = c * sx;  m[1] = s * sx;
    m[4] = -s * sy; m[5] = c * sy;
    m[10] = 1.0f;
    m[12] = tx;     m[13] = ty;     m[15] = 1.0f;
}

static uint64_t h0_now_us(void)
{
    return OSTicksToMicroseconds((uint64_t)OSGetSystemTime());
}

/* ---------- shader flat ---------- */

static WHBGfxShaderGroup g_flat;
static uint32_t g_flat_vs_off, g_flat_ps_off;
static void *g_ident_mvp;   /* identidad, 256 B */
static void *g_white_tint;  /* (1,1,1,1), 256 B */

/* Vértice flat: x, y, r, g, b (20 bytes) */
#define H0_FLAT_STRIDE (5 * sizeof(float))

static BOOL h0_flat_init(void)
{
    if (!WHBGfxLoadGFDShaderGroup(&g_flat, 0, flat_gsh)) {
        WHBLogPrintf("fallo: carga flat_gsh");
        return FALSE;
    }
    if (!WHBGfxInitShaderAttribute(&g_flat, "inPos", 0, 0, GX2_ATTRIB_FORMAT_FLOAT_32_32) ||
        !WHBGfxInitShaderAttribute(&g_flat, "inColor", 0, 8, GX2_ATTRIB_FORMAT_FLOAT_32_32_32) ||
        !WHBGfxInitFetchShader(&g_flat)) {
        WHBLogPrintf("fallo: atributos flat");
        return FALSE;
    }
    if (g_flat.vertexShader->uniformBlockCount < 1 || g_flat.pixelShader->uniformBlockCount < 1) {
        WHBLogPrintf("fallo: flat sin uniform blocks");
        return FALSE;
    }
    g_flat_vs_off = g_flat.vertexShader->uniformBlocks[0].offset;
    g_flat_ps_off = g_flat.pixelShader->uniformBlocks[0].offset;

    g_ident_mvp = h0_alloc(256, GX2_UNIFORM_BLOCK_ALIGNMENT);
    g_white_tint = h0_alloc(256, GX2_UNIFORM_BLOCK_ALIGNMENT);
    if (!g_ident_mvp || !g_white_tint) {
        return FALSE;
    }
    float m[16];
    h0_mvp(m, 1, 1, 0, 0, 0);
    h0_put_swapped(g_ident_mvp, m, 16);
    const float w[4] = {1, 1, 1, 1};
    h0_put_swapped(g_white_tint, w, 4);
    h0_invalidate_uniforms(g_ident_mvp, 256);
    h0_invalidate_uniforms(g_white_tint, 256);
    return TRUE;
}

/* Selecciona el shader flat y su buffer de vértices. */
static void h0_flat_use(const void *vbuf, uint32_t vbytes)
{
    GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
    GX2SetFetchShader(&g_flat.fetchShader);
    GX2SetVertexShader(g_flat.vertexShader);
    GX2SetPixelShader(g_flat.pixelShader);
    GX2SetAttribBuffer(0, vbytes, H0_FLAT_STRIDE, vbuf);
}

static void h0_flat_uniforms(const void *mvp /*64 B*/, const void *tint /*16 B*/)
{
    GX2SetVertexUniformBlock(g_flat_vs_off, 64, mvp);
    GX2SetPixelUniformBlock(g_flat_ps_off, 16, tint);
}

/* ---------- pantalla ---------- */

static void h0_screen_size(float *w, float *h)
{
    GX2ColorBuffer *cb = WHBGfxGetTVColourBuffer();
    *w = (float)cb->surface.width;
    *h = (float)cb->surface.height;
}

/* Las maquetas usan coordenadas de diseño 1280x720; el buffer real puede ser 1920x1080 (Cemu lo es). */
#define H0_DW 1280.0f
#define H0_DH 720.0f

/* factor de escala de píxeles de diseño a píxeles reales del buffer de TV */
static float h0_k(void)
{
    float w, h;
    h0_screen_size(&w, &h);
    return w / H0_DW;
}

/* ---------- fuente 5x7 ---------- */

typedef struct {
    char c;
    uint8_t rows[7]; /* 5 bits por fila, bit 4 = columna izquierda */
} H0Glyph;

static const H0Glyph kGlyphs[] = {
    {'0', {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}},
    {'1', {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'2', {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}},
    {'3', {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E}},
    {'4', {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}},
    {'5', {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}},
    {'6', {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}},
    {'7', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
    {'8', {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}},
    {'9', {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}},
    {'A', {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'B', {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}},
    {'C', {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}},
    {'D', {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E}},
    {'E', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}},
    {'F', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}},
    {'G', {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}},
    {'H', {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'I', {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'J', {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}},
    {'K', {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}},
    {'L', {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}},
    {'M', {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}},
    {'N', {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}},
    {'O', {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
    {'P', {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}},
    {'Q', {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}},
    {'R', {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}},
    {'S', {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}},
    {'T', {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
    {'U', {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
    {'V', {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}},
    {'W', {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A}},
    {'X', {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}},
    {'Y', {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}},
    {'Z', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}},
    {'.', {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}},
    {',', {0x00, 0x00, 0x00, 0x00, 0x0C, 0x04, 0x08}},
    {':', {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00}},
    {'-', {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}},
    {'/', {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10}},
    {'(', {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}},
    {')', {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}},
    {'%', {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}},
    {'=', {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00}},
    {'+', {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}},
    {'_', {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F}},
    {'>', {0x10, 0x08, 0x04, 0x02, 0x04, 0x08, 0x10}},
    {'<', {0x01, 0x02, 0x04, 0x08, 0x04, 0x02, 0x01}},
    {'[', {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E}},
    {']', {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E}},
    {'?', {0x0E, 0x11, 0x01, 0x06, 0x04, 0x00, 0x04}},
};

static const H0Glyph *h0_glyph(char c)
{
    if (c >= 'a' && c <= 'z') {
        c = (char)(c - 'a' + 'A');
    }
    for (unsigned i = 0; i < sizeof(kGlyphs) / sizeof(kGlyphs[0]); i++) {
        if (kGlyphs[i].c == c) {
            return &kGlyphs[i];
        }
    }
    return c == ' ' ? NULL : &kGlyphs[sizeof(kGlyphs) / sizeof(kGlyphs[0]) - 1]; /* '?' */
}

/* ---------- texto como quads ---------- */

#define H0_TXT_MAX_QUADS 24000

static float *g_txt_buf;     /* memoria GPU */
static uint32_t g_txt_quads;

static BOOL h0_txt_init(void)
{
    g_txt_buf = h0_alloc(H0_TXT_MAX_QUADS * 6 * H0_FLAT_STRIDE, GX2_VERTEX_BUFFER_ALIGNMENT);
    return g_txt_buf != NULL;
}

static void h0_txt_clear(void)
{
    g_txt_quads = 0;
}

static void h0_txt_quad(float x0, float y0, float x1, float y1, float r, float g, float b)
{
    if (!g_txt_buf || g_txt_quads >= H0_TXT_MAX_QUADS) {
        return;
    }
    float *v = g_txt_buf + (size_t)g_txt_quads * 6 * 5;
    const float p[6][2] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y0}, {x1, y1}, {x0, y1}};
    for (int i = 0; i < 6; i++) {
        v[i * 5 + 0] = p[i][0];
        v[i * 5 + 1] = p[i][1];
        v[i * 5 + 2] = r;
        v[i * 5 + 3] = g;
        v[i * 5 + 4] = b;
    }
    g_txt_quads++;
}

/* Imprime texto en coordenadas de píxel de la pantalla de TV (origen arriba-izquierda). */
static void h0_txt_print(float px, float py, int scale, float r, float g, float b, const char *fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);

    float ux = 2.0f / H0_DW, uy = 2.0f / H0_DH;
    float s = (float)scale;

    for (const char *c = line; *c; c++, px += 6.0f * s) {
        const H0Glyph *gl = h0_glyph(*c);
        if (!gl) {
            continue;
        }
        for (int row = 0; row < 7; row++) {
            for (int col = 0; col < 5; col++) {
                if (gl->rows[row] & (0x10 >> col)) {
                    float x = px + (float)col * s, y = py + (float)row * s;
                    h0_txt_quad(x * ux - 1.0f, 1.0f - y * uy, (x + s) * ux - 1.0f, 1.0f - (y + s) * uy, r, g, b);
                }
            }
        }
    }
}

static void h0_txt_upload(void)
{
    if (!g_txt_buf) {
        return;
    }
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, g_txt_buf,
                  g_txt_quads * 6 * (uint32_t)H0_FLAT_STRIDE);
}

static void h0_txt_draw(void)
{
    if (g_txt_quads == 0) {
        return;
    }
    h0_flat_use(g_txt_buf, g_txt_quads * 6 * (uint32_t)H0_FLAT_STRIDE);
    h0_flat_uniforms(g_ident_mvp, g_white_tint);
    GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, g_txt_quads * 6, 0, 1);
}
