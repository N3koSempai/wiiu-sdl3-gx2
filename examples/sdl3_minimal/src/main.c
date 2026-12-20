/* Minimal SDL3 smoke test for Wii U: proves the toolchain + SDL3 link and package.
 * Build with: ../../tools/wiiu-cmake.sh -B build -S .
 */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

int main(int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    SDL_Log("SDL %d.%d.%d on Wii U", SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_MICRO_VERSION);

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init(SDL_INIT_VIDEO) failed: %s", SDL_GetError());
        return 1;
    }

    SDL_Window *window = SDL_CreateWindow("SDL3 Wii U", 640, 480, 0);
    if (!window) {
        SDL_Log("SDL_CreateWindow failed: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_Log("window created, driver=%s", SDL_GetCurrentVideoDriver());

    SDL_Renderer *renderer = SDL_CreateRenderer(window, NULL);
    if (renderer) {
        SDL_Log("renderer created, driver=%s", SDL_GetRendererName(renderer));
    } else {
        SDL_Log("SDL_CreateRenderer failed: %s", SDL_GetError());
    }

    for (int i = 0; i < 300; i++) {   /* ~5 s at 60 Hz */
        if (renderer) {
            /* Visible check: rojo -> verde -> azul, 100 frames cada uno. */
            SDL_SetRenderDrawColor(renderer, (i / 100) == 0 ? 255 : 0,
                                   (i / 100) == 1 ? 255 : 0, (i / 100) == 2 ? 255 : 0, 255);
            SDL_RenderClear(renderer);
            SDL_RenderPresent(renderer);
        }
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) {
                i = 300;
            }
        }
        SDL_Delay(16);
    }

    if (renderer) {
        SDL_DestroyRenderer(renderer);
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
