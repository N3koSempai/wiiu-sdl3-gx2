/* Prueba del módulo Aroma de SDL3: esta app NO incluye SDL, lo toma del módulo `homebrew_sdl3` (sdl3.wms).
 * Fase A (renderer 2D): rojo -> verde -> azul, ~1 s cada uno.
 * Fase B (SDL_gpu sobre GX2): amarillo -> magenta -> cian, ~1 s cada uno.
 * Si todo va bien termina solo (pantalla blanca 2 s). Cualquier fallo se muestra con colores y se registra por SDL_Log. */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

static void pump(void) { SDL_Event e; while (SDL_PollEvent(&e)) {} }

int main(int argc, char *argv[]) {
    (void) argc; (void) argv;
    SDL_Log("SDL %d.%d.%d (version en ejecucion %d)", SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_MICRO_VERSION, SDL_GetVersion());
    if (!SDL_Init(SDL_INIT_VIDEO)) { SDL_Log("SDL_Init: %s", SDL_GetError()); return 1; }

    /* Fase A: renderer 2D */
    SDL_Window *w = SDL_CreateWindow("modulo SDL3", 1280, 720, 0);
    SDL_Renderer *r = w ? SDL_CreateRenderer(w, NULL) : NULL;
    if (!r) { SDL_Log("renderer: %s", SDL_GetError()); SDL_Quit(); return 2; }
    for (int i = 0; i < 180; i++) {
        int k = i / 60;
        SDL_SetRenderDrawColor(r, k == 0 ? 255 : 0, k == 1 ? 255 : 0, k == 2 ? 255 : 0, 255);
        SDL_RenderClear(r); SDL_RenderPresent(r); pump(); SDL_Delay(16);
    }
    SDL_DestroyRenderer(r); SDL_DestroyWindow(w);

    /* Fase B: SDL_gpu */
    SDL_GPUDevice *dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, NULL);
    w = SDL_CreateWindow("modulo SDL3 gpu", 1280, 720, 0);
    if (!dev || !w || !SDL_ClaimWindowForGPUDevice(dev, w)) {
        SDL_Log("gpu: %s", SDL_GetError());
        SDL_Renderer *e = SDL_CreateRenderer(w, NULL);
        for (int i = 0; e && i < 180; i++) { SDL_SetRenderDrawColor(e, 255, 0, 0, 255); SDL_RenderClear(e); SDL_RenderPresent(e); SDL_Delay(16); }
        SDL_Quit(); return 3;
    }
    for (int i = 0; i < 180; i++) {
        int k = i / 60;
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
        SDL_GPUTexture *sc = NULL;
        if (cb && SDL_WaitAndAcquireGPUSwapchainTexture(cb, w, &sc, NULL, NULL) && sc) {
            SDL_GPUColorTargetInfo ct = {0};
            ct.texture = sc; ct.load_op = SDL_GPU_LOADOP_CLEAR; ct.store_op = SDL_GPU_STOREOP_STORE;
            ct.clear_color = (SDL_FColor){ k != 2 ? 1.f : 0.f, k == 2 ? 1.f : 0.f, k != 0 ? 1.f : 0.f, 1.f };
            SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
            SDL_EndGPURenderPass(rp);
        }
        if (cb) SDL_SubmitGPUCommandBuffer(cb);
        pump();
    }
    SDL_ReleaseWindowFromGPUDevice(dev, w);
    SDL_DestroyGPUDevice(dev); SDL_DestroyWindow(w);

    /* Fin: blanco 2 s con renderer para indicar éxito */
    w = SDL_CreateWindow("fin", 1280, 720, 0); r = w ? SDL_CreateRenderer(w, NULL) : NULL;
    for (int i = 0; r && i < 120; i++) { SDL_SetRenderDrawColor(r, 255, 255, 255, 255); SDL_RenderClear(r); SDL_RenderPresent(r); pump(); SDL_Delay(16); }
    SDL_Quit();
    return 0;
}
