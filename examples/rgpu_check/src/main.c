/* rgpu_check: orientation test of SDL's "gpu" render driver on the GX2 backend.
 * Expected picture (logical 640x480, letterboxed): RED square top-left, GREEN top-right, BLUE bottom-left, WHITE bottom-right;
 * a texture in the centre whose 4x4 pixels are: top-left YELLOW, top-right CYAN, bottom-left MAGENTA, bottom-right ORANGE, and a
 * diagonal line from the top-left to the bottom-right corner. If the image is flipped vertically, the red square is at the bottom. */
#include <SDL3/SDL.h>
#include <whb/log.h>
#include <whb/log_udp.h>

static void SDLCALL log_to_udp(void *ud, int category, SDL_LogPriority prio, const char *msg)
{
    (void)ud; (void)category; (void)prio;
    WHBLogPrintf("%s", msg);
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    WHBLogUdpInit();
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
