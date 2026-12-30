// Cost of one screen upload: SDL_UpdateTexture (before) against ScreenTarget's kept staging buffer (after).
// Usage: mh4u-upload-bench [frames]. CPU time of the call, and of call + GPU finishing the frame.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

#include "graphics_pipeline.h"

int main(int argc, char** argv) {
    const int frames = argc > 1 ? std::max(10, std::atoi(argv[1])) : 300;
    if (!SDL_Init(SDL_INIT_VIDEO)) return std::printf("no video: %s\n", SDL_GetError()), 77;
    SDL_GPUDevice* device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
    SDL_Renderer* r = device ? SDL_CreateGPURenderer(device, nullptr) : nullptr;
    if (!r) return std::printf("no GPU renderer: %s\n", SDL_GetError()), 77;
    std::printf("size,path,call_avg_ms,call_p99_ms,frame_avg_ms\n");
    for (const int scale : {1, 2, 4, 6, 10}) {
        const int w = 400 * scale, h = 240 * scale;
        std::shared_ptr<const std::vector<uint8_t>> picture[2] = {
            std::make_shared<std::vector<uint8_t>>(static_cast<size_t>(w) * h * 4, 40),
            std::make_shared<std::vector<uint8_t>>(static_cast<size_t>(w) * h * 4, 200)};
        for (int round = 0; round < 4; ++round) {  // before, after, before, after (order effects show)
            const bool after = round & 1;
            linux_port::ScreenTarget target;
            linux_port::Settings s;
            s.scaling_filter = "linear";
            SDL_Texture* plain = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, w, h);
            SDL_Texture* out = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, 400, 240);
            std::vector<double> call;
            double total = 0;
            for (int f = -20; f < frames; ++f) {
                const auto& p = picture[f & 1];
                const Uint64 t0 = SDL_GetTicksNS();
                if (after) target.Update(r, p, w, h, s, 16384);
                else SDL_UpdateTexture(plain, nullptr, p->data(), w * 4);
                const Uint64 t1 = SDL_GetTicksNS();
                SDL_SetRenderTarget(r, out);
                SDL_RenderTexture(r, after ? target.Texture() : plain, nullptr, nullptr);
                SDL_SetRenderTarget(r, nullptr);
                SDL_FlushRenderer(r);
                SDL_RenderPresent(r);
                SDL_WaitForGPUIdle(device);
                if (f < 0) continue;
                call.push_back((t1 - t0) / 1e6);
                total += (SDL_GetTicksNS() - t0) / 1e6;
            }
            std::sort(call.begin(), call.end());
            double sum = 0;
            for (double v : call) sum += v;
            std::printf("%dx%d,%s,%.3f,%.3f,%.3f\n", w, h, after ? "after" : "before", sum / call.size(),
                        call[call.size() * 99 / 100], total / frames);
            std::fflush(stdout);
            SDL_DestroyTexture(plain);
            SDL_DestroyTexture(out);
        }
    }
    SDL_DestroyRenderer(r);
    SDL_DestroyGPUDevice(device);
    SDL_Quit();
    return 0;
}
