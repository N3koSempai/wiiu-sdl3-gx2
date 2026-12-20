/* portlib_test: an ordinary SDL3 app. It knows nothing about GX2, ProcUI or this project: it only uses the installed
 * wiiu-sdl3-gx2 portlib (see tools/build-portlib.sh). It clears the TV/GamePad window red, magenta, cyan and white
 * (2 seconds each) with SDL_gpu and then returns from main() like any SDL program. */
#include <SDL3/SDL.h>

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    SDL_GPUDevice *dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, NULL);
    SDL_Window *win = SDL_CreateWindow("portlib_test", 1280, 720, 0);
    if (!dev || !win || !SDL_ClaimWindowForGPUDevice(dev, win)) {
        SDL_Log("setup failed: %s", SDL_GetError());
        return 1;
    }

    const Uint64 start = SDL_GetTicks();
    bool running = true;
    while (running && SDL_GetTicks() - start < 8000) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) {
                running = false;
            }
        }
        const int k = (int)((SDL_GetTicks() - start) / 2000);   /* 0 red, 1 magenta, 2 cyan, 3 white */
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
        SDL_GPUTexture *tex = NULL;
        if (cb && SDL_WaitAndAcquireGPUSwapchainTexture(cb, win, &tex, NULL, NULL) && tex) {
            SDL_GPUColorTargetInfo ct;
            SDL_zero(ct);
            ct.texture = tex;
            ct.load_op = SDL_GPU_LOADOP_CLEAR;
            ct.store_op = SDL_GPU_STOREOP_STORE;
            ct.clear_color = (SDL_FColor){ k != 2 ? 1.f : 0.f, k >= 2 ? 1.f : 0.f, k != 0 ? 1.f : 0.f, 1.f };
            SDL_EndGPURenderPass(SDL_BeginGPURenderPass(cb, &ct, 1, NULL));
        }
        if (cb) {
            SDL_SubmitGPUCommandBuffer(cb);
        }
    }

    SDL_ReleaseWindowFromGPUDevice(dev, win);
    SDL_DestroyGPUDevice(dev);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
