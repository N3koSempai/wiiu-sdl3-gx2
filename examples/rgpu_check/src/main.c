/* rgpu_check: orientation test of SDL's "gpu" render driver on the GX2 backend.
 * Expected picture (logical 640x480, letterboxed): RED square top-left, GREEN top-right, BLUE bottom-left, WHITE bottom-right;
 * a texture in the centre whose 4x4 pixels are: top-left YELLOW, top-right CYAN, bottom-left MAGENTA, bottom-right ORANGE, and a
 * diagonal line from the top-left to the bottom-right corner. If the image is flipped vertically, the red square is at the bottom.
 *
 * The row of seven squares at the top goes through the renderer's "advanced" fragment shader (several textures at once):
 * palette with nearest, linear and pixel art scaling (GREEN), IYUV, YV12, NV12 and NV21 (RED). Their pixels are also read back
 * from a render target and checked: PASS/FAIL lines go to UDP and to sd:/rgpu_check.txt. Cemu reads render targets back as
 * zeros, so there only the picture counts.
 *
 * The square at the bottom centre is filled with RED in an ARGB8888 render target, which is then drawn on screen. */
#include <SDL3/SDL.h>
#include <whb/log.h>
#include <whb/log_udp.h>
#include <stdio.h>

static void SDLCALL log_to_udp(void *ud, int category, SDL_LogPriority prio, const char *msg)
{
    (void)ud; (void)category; (void)prio;
    WHBLogPrintf("%s", msg);
    FILE *f = fopen("fs:/vol/external01/rgpu_check.txt", "a");
    if (f) {
        fprintf(f, "%s\n", msg);
        fclose(f);
    }
}

#define NUM_TESTS 7
static const char *test_names[NUM_TESTS] = { "palette nearest", "palette linear", "palette pixelart", "IYUV", "YV12", "NV12", "NV21" };
static SDL_Texture *tests[NUM_TESTS];
static SDL_Texture *through_target;   /* ARGB8888 render target filled with red and then shown on screen */

static void create_tests(SDL_Renderer *r)
{
    static Uint8 indices[8 * 8], luma[8 * 8], cb[4 * 4], cr[4 * 4], uv[8 * 4], vu[8 * 4];
    SDL_Palette *pal = SDL_CreatePalette(256);
    const SDL_Color green = { 0, 255, 0, 255 };
    SDL_SetPaletteColors(pal, &green, 7, 1);   /* every texel is index 7; the other entries stay white */
    SDL_memset(indices, 7, sizeof(indices));
    /* Red in limited-range BT.601: swapping or losing U or V gives another colour. */
    SDL_memset(luma, 81, sizeof(luma));
    SDL_memset(cb, 90, sizeof(cb));
    SDL_memset(cr, 240, sizeof(cr));
    for (int i = 0; i < 4 * 4; i++) {
        uv[2 * i] = 90;  uv[2 * i + 1] = 240;
        vu[2 * i] = 240; vu[2 * i + 1] = 90;
    }
    static const SDL_PixelFormat formats[NUM_TESTS] = { SDL_PIXELFORMAT_INDEX8, SDL_PIXELFORMAT_INDEX8, SDL_PIXELFORMAT_INDEX8,
        SDL_PIXELFORMAT_IYUV, SDL_PIXELFORMAT_YV12, SDL_PIXELFORMAT_NV12, SDL_PIXELFORMAT_NV21 };
    static const SDL_ScaleMode modes[3] = { SDL_SCALEMODE_NEAREST, SDL_SCALEMODE_LINEAR, SDL_SCALEMODE_PIXELART };
    for (int i = 0; i < NUM_TESTS; i++) {
        SDL_Texture *t = SDL_CreateTexture(r, formats[i], SDL_TEXTUREACCESS_STATIC, 8, 8);
        bool ok = t != NULL;
        if (ok && i < 3) {
            ok = SDL_SetTexturePalette(t, pal) && SDL_UpdateTexture(t, NULL, indices, 8) && SDL_SetTextureScaleMode(t, modes[i]);
        } else if (ok && i < 5) {
            ok = SDL_UpdateYUVTexture(t, NULL, luma, 8, cb, 4, cr, 4);
        } else if (ok) {
            ok = SDL_UpdateNVTexture(t, NULL, luma, 8, formats[i] == SDL_PIXELFORMAT_NV12 ? uv : vu, 8);
        }
        if (!ok) {
            SDL_Log("FAIL %s: %s", test_names[i], SDL_GetError());
        }
        tests[i] = t;
    }
    SDL_DestroyPalette(pal);   /* the textures keep their reference */
}

static void draw_tests(SDL_Renderer *r)
{
    for (int i = 0; i < NUM_TESTS; i++) {
        SDL_FRect dst = { 120.0f + 58.0f * i, 20, 50, 50 };
        if (tests[i]) {
            static int logged;
            if (!SDL_RenderTexture(r, tests[i], NULL, &dst) && logged++ < 7) {
                SDL_Log("draw %s: %s", test_names[i], SDL_GetError());
            }
        }
    }
}

static void create_through_target(SDL_Renderer *r)
{
    through_target = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 50, 50);
    if (!through_target || !SDL_SetRenderTarget(r, through_target)) {
        SDL_Log("FAIL ARGB8888 render target: %s", SDL_GetError());
        return;
    }
    SDL_SetRenderDrawColor(r, 255, 0, 0, 255);
    SDL_RenderClear(r);
    SDL_SetRenderTarget(r, NULL);
}

static void check_tests(SDL_Renderer *r)
{
    SDL_Texture *target = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 640, 480);
    SDL_SetRenderTarget(r, target);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
    SDL_RenderClear(r);
    draw_tests(r);
    int failed = 0;
    for (int i = 0; i < NUM_TESTS; i++) {
        const SDL_Rect centre = { 145 + 58 * i, 45, 1, 1 };
        SDL_Surface *s = SDL_RenderReadPixels(r, &centre);
        Uint8 red = 0, green = 0, blue = 0, alpha = 0;
        if (s) {
            SDL_ReadSurfacePixel(s, 0, 0, &red, &green, &blue, &alpha);
            SDL_DestroySurface(s);
        }
        const bool ok = tests[i] && (i < 3 ? (green > 200 && red < 60 && blue < 60) : (red > 200 && green < 60 && blue < 60));
        failed += !ok;
        SDL_Log("%s %s: %u %u %u", ok ? "PASS" : "FAIL", test_names[i], red, green, blue);
    }
    SDL_Log("rgpu_check: %d results, %d failed", NUM_TESTS, failed);

    /* Controls that do not use the advanced shader: a red fill and a red RGB texture, read back from the same target. */
    static const Uint32 red_px[4] = { 0xFFFF0000, 0xFFFF0000, 0xFFFF0000, 0xFFFF0000 };
    SDL_Texture *red_tex = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 2, 2);
    SDL_UpdateTexture(red_tex, NULL, red_px, 8);
    const SDL_FRect fill = { 0, 0, 50, 50 }, quad = { 60, 0, 50, 50 };
    SDL_SetRenderDrawColor(r, 255, 0, 0, 255);
    SDL_RenderFillRect(r, &fill);
    SDL_RenderTexture(r, red_tex, NULL, &quad);
    for (int i = 0; i < 2; i++) {
        const SDL_Rect centre = { 25 + 60 * i, 25, 1, 1 };
        SDL_Surface *s = SDL_RenderReadPixels(r, &centre);
        Uint8 red = 0, green = 0, blue = 0, alpha = 0;
        if (s) {
            SDL_ReadSurfacePixel(s, 0, 0, &red, &green, &blue, &alpha);
            SDL_DestroySurface(s);
        }
        SDL_Log("CONTROL %s (expected red): %u %u %u", i ? "red texture" : "red fill", red, green, blue);
    }
    SDL_DestroyTexture(red_tex);
    SDL_SetRenderTarget(r, NULL);
    SDL_DestroyTexture(target);
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    WHBLogUdpInit();
    remove("fs:/vol/external01/rgpu_check.txt");
    SDL_SetLogOutputFunction(log_to_udp, NULL);
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        return 1;
    }
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "gpu");
#ifdef RGPU_CEMU
    SDL_SetHint("SDL_GPU_GX2_UBO_INVALIDATE", "perpush");
#endif
    SDL_Window *win = NULL;
    SDL_Renderer *r = NULL;
    if (!SDL_CreateWindowAndRenderer("rgpu_check", 640, 480, 0, &win, &r)) {
        SDL_Log("rgpu_check: create failed: %s", SDL_GetError());
        return 1;
    }
    SDL_Log("rgpu_check: renderer = %s", SDL_GetRendererName(r));
    SDL_SetRenderLogicalPresentation(r, 640, 480, SDL_LOGICAL_PRESENTATION_LETTERBOX);

    static const Uint32 px[16] = {   /* 4x4 ARGB8888, row 0 is the top */
        0xFFFFFF00, 0xFFFFFF00, 0xFF00FFFF, 0xFF00FFFF,
        0xFFFFFF00, 0xFFFFFF00, 0xFF00FFFF, 0xFF00FFFF,
        0xFFFF00FF, 0xFFFF00FF, 0xFFFF8000, 0xFFFF8000,
        0xFFFF00FF, 0xFFFF00FF, 0xFFFF8000, 0xFFFF8000 };
    SDL_Texture *tex = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 4, 4);
    if (tex) {
        SDL_UpdateTexture(tex, NULL, px, 4 * 4);
        SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
    } else {
        SDL_Log("rgpu_check: texture failed: %s", SDL_GetError());
    }
    create_tests(r);
    check_tests(r);
    create_through_target(r);
    for (int i = 0; i < 600; i++) {
        SDL_SetRenderDrawColor(r, 30, 30, 30, 255);
        SDL_RenderClear(r);
        SDL_FRect a = {0, 0, 100, 100}, b = {540, 0, 100, 100}, c = {0, 380, 100, 100}, d = {540, 380, 100, 100};
        SDL_SetRenderDrawColor(r, 255, 0, 0, 255);   SDL_RenderFillRect(r, &a);
        SDL_SetRenderDrawColor(r, 0, 255, 0, 255);   SDL_RenderFillRect(r, &b);
        SDL_SetRenderDrawColor(r, 0, 0, 255, 255);   SDL_RenderFillRect(r, &c);
        SDL_SetRenderDrawColor(r, 255, 255, 255, 255); SDL_RenderFillRect(r, &d);
        SDL_SetRenderDrawColor(r, 255, 255, 255, 255); SDL_RenderLine(r, 0, 0, 639, 479);
        if (tex) {
            SDL_FRect t = {220, 140, 200, 200};
            SDL_RenderTexture(r, tex, NULL, &t);
        }
        draw_tests(r);
        const SDL_FRect through = { 295, 400, 50, 50 };
        SDL_RenderTexture(r, through_target, NULL, &through);
        SDL_RenderPresent(r);
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) {
                i = 600;
            }
        }
        if (i == 5) {
            SDL_Log("rgpu_check: drawing");
        }
    }
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(r);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
