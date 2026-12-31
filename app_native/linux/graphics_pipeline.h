// Real graphics post-processing & presentation pipeline for the Linux port:
//   1. Exact internal render-target resizing (0.2x..4.0x, step 0.1x, or custom WxH)
//   2. Genuine luminance-based FXAA (Fast Approximate Anti-Aliasing, quality 0..2)
//   3. Color grading LUT (brightness, contrast, gamma)
//   4. Scaling filters: nearest, linear, sharp-bilinear, lanczos (3-lobe windowed sinc)
//   5. Hardware capability probing (SDL3 renderer, max texture size, Wayland/X11, audio driver)
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/graphics_config.h"
#include "core/settings.h"

namespace linux_port {

struct GpuCapabilities {
    std::string renderer_name = "unknown";
    std::string video_driver = "unknown";
    std::string audio_driver = "unknown";
    int max_texture_size = 4096;
    bool supports_vsync = true;
    bool supports_fxaa = true;
    bool supports_sharp_bilinear = true;
    bool supports_lanczos = true;
    int display_w = 0;
    int display_h = 0;
    float display_refresh_hz = 60.0f;
    float content_scale = 1.0f;
};

GpuCapabilities QueryCapabilities(SDL_Window* window, SDL_Renderer* renderer);

// Pure CPU/buffer helpers (unit-testable without a GPU or window):
// Resamples an RGBA8 image from (src_w, src_h) to (dst_w, dst_h) using the chosen filter.
void ResampleRgba(const uint8_t* src, int src_w, int src_h,
                  uint8_t* dst, int dst_w, int dst_h,
                  const std::string& filter);

// Applies luminance-based FXAA in-place (using scratch buffer) to an RGBA8 image.
// quality: 0 = fast, 1 = balanced, 2 = high.
void ApplyFxaaRgba(std::vector<uint8_t>& rgba, int width, int height,
                   int quality, std::vector<uint8_t>& scratch);

// Applies brightness/contrast/gamma LUT in-place to an RGBA8 image.
void ApplyColorGradeRgba(std::vector<uint8_t>& rgba, float brightness, float contrast, float gamma);

// The Windows colour filter (colour_filter.h: gamma, then one affine map) applied on the CPU to an RGBA8 image.
// Alpha is kept. Does nothing when every control is 0.
void ApplyColourAdjustRgba(std::vector<uint8_t>& rgba, const ColourAdjust& colour);

// The size the picture's passes work at, from the settings' render scale or custom resolution.
Resolution InternalSize(int src_w, int src_h, const Settings& settings, int max_tex_dim);

// Manages one screen's internal render target buffer + SDL_Texture with safe lazy reallocation.
class ScreenTarget {
public:
    ~ScreenTarget() { Reset(); }

    bool Update(SDL_Renderer* renderer,
                const std::shared_ptr<const std::vector<uint8_t>>& pixels,
                int src_w, int src_h,
                const Settings& settings,
                int max_tex_dim,
                int dst_hint_w = 0, int dst_hint_h = 0,
                bool gpu_resize = false);  // true: uploaded at its own size, PostFx resizes to Internal*()

    SDL_Texture* Texture() const { return texture_; }
    int InternalWidth() const { return internal_w_; }
    int InternalHeight() const { return internal_h_; }
    int SourceWidth() const { return src_w_; }
    int SourceHeight() const { return src_h_; }
    int TextureWidth() const { return tex_w_; }
    int TextureHeight() const { return tex_h_; }
    void Reset();

private:
    // On SDL's GPU renderer: one staging buffer kept for the screen (SDL_UpdateTexture makes and frees one per call).
    bool Upload(SDL_Renderer* renderer, const uint8_t* pixels, int w, int h);

    SDL_GPUDevice* device_ = nullptr;
    SDL_GPUTransferBuffer* staging_ = nullptr;
    size_t staging_bytes_ = 0;
    SDL_Texture* texture_ = nullptr;
    int tex_w_ = 0;
    int tex_h_ = 0;
    int src_w_ = 0;
    int src_h_ = 0;
    int internal_w_ = 0;
    int internal_h_ = 0;
    std::shared_ptr<const std::vector<uint8_t>> last_keep_;
    std::string last_signature_;
    std::vector<uint8_t> work_;
    std::vector<uint8_t> scratch_;
    std::vector<uint8_t> scaled_;
};

}  // namespace linux_port
