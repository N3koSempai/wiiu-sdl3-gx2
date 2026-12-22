/* net_probe: checks the remote workflow. It sends everything SDL logs over UDP (wut's WHBLogUdp, broadcast to port 4405) and
 * draws with SDL_gpu for ~20 s, logging once per second. Start the receiver on the PC (tools/dev-run.sh does it) and you see the lines. */
#include <SDL3/SDL.h>
#include <whb/log.h>
#include <whb/log_udp.h>
#ifdef NET_PROBE_HOST
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <string.h>
/* Unicast variant: send every line straight to NET_PROBE_HOST:4405 instead of broadcasting (some routers drop broadcast). */
static int g_sock = -1;
static struct sockaddr_in g_dst;
static void unicast_init(void)
{
    unsigned a, b, c, d;
    if (SDL_sscanf(NET_PROBE_HOST, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) {
        return;
    }
    memset(&g_dst, 0, sizeof(g_dst));
    g_dst.sin_family = AF_INET;
    g_dst.sin_port = htons(4405);
    g_dst.sin_addr.s_addr = htonl((a << 24) | (b << 16) | (c << 8) | d);
    g_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
}
#endif

static void SDLCALL log_out(void *ud, int category, SDL_LogPriority prio, const char *msg)
{
    (void)ud; (void)category; (void)prio;
#ifdef NET_PROBE_HOST
    if (g_sock >= 0) {
        sendto(g_sock, msg, strlen(msg), 0, (struct sockaddr *)&g_dst, sizeof(g_dst));
        return;
    }
#endif
    WHBLogPrintf("%s", msg);
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    WHBLogUdpInit();
#ifdef NET_PROBE_HOST
    unicast_init();
#endif
    SDL_SetLogOutputFunction(log_out, NULL);
    SDL_Log("net_probe: start (SDL %d.%d.%d)", SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_MICRO_VERSION);

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("net_probe: SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    SDL_GPUDevice *dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_PRIVATE, false, NULL);
    SDL_Window *win = SDL_CreateWindow("net_probe", 1280, 720, 0);
    if (!dev || !win || !SDL_ClaimWindowForGPUDevice(dev, win)) {
        SDL_Log("net_probe: setup failed: %s", SDL_GetError());
        return 1;
    }
    SDL_Log("net_probe: GPU driver = %s", SDL_GetGPUDeviceDriver(dev));

    const Uint64 start = SDL_GetTicks();
    Uint64 last_log = 0;
    Uint32 frames = 0;
    bool running = true;
    while (running && SDL_GetTicks() - start < 20000) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) {
                SDL_Log("net_probe: SDL_EVENT_QUIT");
                running = false;
            }
        }
        const float t = (float)((SDL_GetTicks() - start) % 2000) / 2000.f;
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
        SDL_GPUTexture *tex = NULL;
        if (cb && SDL_WaitAndAcquireGPUSwapchainTexture(cb, win, &tex, NULL, NULL) && tex) {
            SDL_GPUColorTargetInfo ct;
            SDL_zero(ct);
            ct.texture = tex;
            ct.load_op = SDL_GPU_LOADOP_CLEAR;
            ct.store_op = SDL_GPU_STOREOP_STORE;
            ct.clear_color = (SDL_FColor){ t, 0.2f, 1.f - t, 1.f };
            SDL_EndGPURenderPass(SDL_BeginGPURenderPass(cb, &ct, 1, NULL));
        }
        if (cb) {
            SDL_SubmitGPUCommandBuffer(cb);
        }
        frames++;
        const Uint64 now = SDL_GetTicks() - start;
        if (now - last_log >= 1000) {
            SDL_Log("net_probe: t=%us frames=%u", (unsigned)(now / 1000), (unsigned)frames);
            last_log = now;
        }
    }

    SDL_Log("net_probe: closing");
    SDL_WaitForGPUIdle(dev);
    SDL_ReleaseWindowFromGPUDevice(dev, win);
    SDL_DestroyGPUDevice(dev);
    SDL_DestroyWindow(win);
    SDL_Quit();
    SDL_Log("net_probe: done");
    WHBLogUdpDeinit();
    return 0;
}
