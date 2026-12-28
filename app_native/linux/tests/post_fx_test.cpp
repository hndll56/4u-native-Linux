// The GPU passes on a real Vulkan device, without a window (lavapipe will do). A slanted black/white edge goes in.
#include <SDL3/SDL.h>

#include <cstdio>
#include <string>
#include <vector>

#include "post_fx.h"

static int failures = 0;
static void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}

struct Image {
    int w = 0, h = 0, grey = 0, inner = 0, outer = 255;
    int red = 0, green = 0;
};

static Image Read(SDL_Renderer* r, SDL_Texture* t, const char* save) {
    float w = 0, h = 0;
    SDL_GetTextureSize(t, &w, &h);
    SDL_SetRenderTarget(r, t);
    SDL_Surface* raw = SDL_RenderReadPixels(r, nullptr);
    SDL_SetRenderTarget(r, nullptr);
    SDL_Surface* s = SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32);
    Image out{static_cast<int>(w), static_cast<int>(h)};
    for (int y = 0; y < s->h; ++y) {
        const Uint8* row = static_cast<const Uint8*>(s->pixels) + y * s->pitch;
        for (int x = 0; x < s->w; ++x) out.grey += row[x * 4] > 20 && row[x * 4] < 235;
    }
    const Uint8* p = static_cast<const Uint8*>(s->pixels);
    out.inner = p[(s->h / 2) * s->pitch + 2 * 4];
    out.outer = p[(s->h / 2) * s->pitch + (s->w - 3) * 4];
    out.red = p[(s->h / 2) * s->pitch + (s->w - 3) * 4];
    out.green = p[(s->h / 2) * s->pitch + (s->w - 3) * 4 + 1];
    if (save) SDL_SaveBMP(s, save);
    SDL_DestroySurface(s);
    SDL_DestroySurface(raw);
    return out;
}

int main() {
    if (!SDL_Init(SDL_INIT_VIDEO)) return std::printf("no video: %s\n", SDL_GetError()), 77;
    SDL_GPUDevice* device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, true, nullptr);
    SDL_Renderer* r = device ? SDL_CreateGPURenderer(device, nullptr) : nullptr;
    if (!r) return std::printf("no GPU renderer (skipped): %s\n", SDL_GetError()), 77;
    linux_port::PostFx fx;
    const bool ready = fx.Init(r);
    Check(ready, "shaders accepted");
    if (!ready) return std::printf("%s\n", SDL_GetError()), 1;

    constexpr int W = 64, H = 64;
    std::vector<Uint32> pixels(W * H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) pixels[y * W + x] = x > 20 + y / 3 ? 0xffffffffu : 0xff000000u;
    SDL_Texture* src = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, W, H);
    SDL_UpdateTexture(src, nullptr, pixels.data(), W * 4);

    linux_port::Settings s;
    s.scaling_filter = "linear";
    Check(fx.Run(src, W, H, s) == src, "nothing on: the picture as it is");
    for (const char* aa : {"fxaa", "smaa"}) {
        s.aa_mode = aa;
        for (int twice = 0; twice < 2; ++twice) {
            const Image i = Read(r, fx.Run(src, W, H, s), (std::string(aa) + ".bmp").c_str());
            Check(i.grey > 20 && i.inner == 0 && i.outer == 255, (std::string(aa) + ": smooths the edge only").c_str());
        }
    }
    s.aa_mode = "none";
    for (const char* f : {"fsr1", "lanczos"}) {
        s.scaling_filter = f;
        const Image i = Read(r, fx.Run(src, W * 3, H * 3, s), (std::string(f) + ".bmp").c_str());
        Check(i.w == W * 3 && i.h == H * 3 && i.inner < 4 && i.outer > 251, (std::string(f) + ": upscales").c_str());
    }
    s.scaling_filter = "linear";
    Image i = Read(r, fx.Run(src, W / 4, H / 4, s), nullptr);
    Check(i.w == W / 4 && i.grey > 0 && i.inner == 0 && i.outer == 255, "supersampling: averaged down");
    s.sharpness = 80;
    i = Read(r, fx.Run(src, W, H, s), nullptr);
    Check(i.inner == 0 && i.outer == 255, "CAS: flat areas unchanged");
    s.sharpness = 0;
    s.post_processing = true;
    s.brightness = -0.5f;
    i = Read(r, fx.Run(src, W, H, s), nullptr);
    Check(i.outer > 120 && i.outer < 135 && i.green == i.red, "colour: brightness");

    fx.Reset();
    SDL_DestroyTexture(src);
    SDL_DestroyRenderer(r);
    SDL_DestroyGPUDevice(device);
    SDL_Quit();
    std::printf("%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
