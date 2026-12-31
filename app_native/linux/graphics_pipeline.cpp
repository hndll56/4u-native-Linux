#include "graphics_pipeline.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace linux_port {
namespace {

inline float Luma(const uint8_t* p) {
    return (0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]) * (1.0f / 255.0f);
}

inline uint8_t ClampByte(float v) {
    return static_cast<uint8_t>(std::clamp(v + 0.5f, 0.0f, 255.0f));
}

inline const uint8_t* SampleClamped(const uint8_t* src, int w, int h, int x, int y) {
    x = std::clamp(x, 0, w - 1);
    y = std::clamp(y, 0, h - 1);
    return src + (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4;
}

inline float Sinc(float x) {
    if (std::fabs(x) < 1e-6f) return 1.0f;
    const float px = 3.14159265358979323846f * x;
    return std::sin(px) / px;
}

inline float LanczosKernel(float x, float a) {
    const float ax = std::fabs(x);
    if (ax >= a) return 0.0f;
    return Sinc(x) * Sinc(x / a);
}

void ResampleNearest(const uint8_t* src, int sw, int sh, uint8_t* dst, int dw, int dh) {
    for (int y = 0; y < dh; ++y) {
        const int sy = std::min(sh - 1, (y * sh) / dh);
        const uint8_t* row = src + static_cast<size_t>(sy) * sw * 4;
        uint8_t* out = dst + static_cast<size_t>(y) * dw * 4;
        for (int x = 0; x < dw; ++x) {
            const int sx = std::min(sw - 1, (x * sw) / dw);
            std::memcpy(out + x * 4, row + sx * 4, 4);
        }
    }
}

void ResampleBilinear(const uint8_t* src, int sw, int sh, uint8_t* dst, int dw, int dh, bool sharp) {
    const float sx_scale = static_cast<float>(sw) / static_cast<float>(dw);
    const float sy_scale = static_cast<float>(sh) / static_cast<float>(dh);
    for (int y = 0; y < dh; ++y) {
        float fy = (static_cast<float>(y) + 0.5f) * sy_scale - 0.5f;
        if (sharp && dh > sh) {
            // Sharp bilinear: keep pixel centers crisp while smoothly blending only the sub-texel boundary.
            const float cell = std::floor(fy + 0.5f);
            const float frac = fy - cell;
            const float k = std::clamp(static_cast<float>(dh) / static_cast<float>(sh), 1.0f, 8.0f);
            fy = cell + std::clamp(frac * k, -0.5f, 0.5f);
        }
        fy = std::clamp(fy, 0.0f, static_cast<float>(sh - 1));
        const int y0 = static_cast<int>(std::floor(fy));
        const int y1 = std::min(y0 + 1, sh - 1);
        const float wy = fy - static_cast<float>(y0);
        uint8_t* out = dst + static_cast<size_t>(y) * dw * 4;

        for (int x = 0; x < dw; ++x) {
            float fx = (static_cast<float>(x) + 0.5f) * sx_scale - 0.5f;
            if (sharp && dw > sw) {
                const float cell = std::floor(fx + 0.5f);
                const float frac = fx - cell;
                const float k = std::clamp(static_cast<float>(dw) / static_cast<float>(sw), 1.0f, 8.0f);
                fx = cell + std::clamp(frac * k, -0.5f, 0.5f);
            }
            fx = std::clamp(fx, 0.0f, static_cast<float>(sw - 1));
            const int x0 = static_cast<int>(std::floor(fx));
            const int x1 = std::min(x0 + 1, sw - 1);
            const float wx = fx - static_cast<float>(x0);

            const uint8_t* p00 = SampleClamped(src, sw, sh, x0, y0);
            const uint8_t* p10 = SampleClamped(src, sw, sh, x1, y0);
            const uint8_t* p01 = SampleClamped(src, sw, sh, x0, y1);
            const uint8_t* p11 = SampleClamped(src, sw, sh, x1, y1);

            for (int c = 0; c < 4; ++c) {
                const float top = p00[c] + (p10[c] - p00[c]) * wx;
                const float bot = p01[c] + (p11[c] - p01[c]) * wx;
                out[x * 4 + c] = ClampByte(top + (bot - top) * wy);
            }
        }
    }
}

void ResampleLanczos(const uint8_t* src, int sw, int sh, uint8_t* dst, int dw, int dh) {
    constexpr float kA = 2.0f;  // Lanczos-2 (crisp, low ringing, fast on CPU)
    const float rx = static_cast<float>(sw) / static_cast<float>(dw);
    const float ry = static_cast<float>(sh) / static_cast<float>(dh);
    const float filter_scale_x = std::max(1.0f, rx);
    const float filter_scale_y = std::max(1.0f, ry);

    // Separable two-pass Lanczos resampling (horizontal -> temp -> vertical).
    std::vector<float> tmp(static_cast<size_t>(dw) * static_cast<size_t>(sh) * 4.0f);
    for (int x = 0; x < dw; ++x) {
        const float cx = (static_cast<float>(x) + 0.5f) * rx - 0.5f;
        const int x_start = static_cast<int>(std::floor(cx - kA * filter_scale_x));
        const int x_end = static_cast<int>(std::ceil(cx + kA * filter_scale_x));
        for (int y = 0; y < sh; ++y) {
            float acc[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            float wsum = 0.0f;
            for (int sx = x_start; sx <= x_end; ++sx) {
                const float w = LanczosKernel((static_cast<float>(sx) - cx) / filter_scale_x, kA);
                if (w == 0.0f) continue;
                const uint8_t* p = SampleClamped(src, sw, sh, sx, y);
                acc[0] += p[0] * w;
                acc[1] += p[1] * w;
                acc[2] += p[2] * w;
                acc[3] += p[3] * w;
                wsum += w;
            }
            const float inv = (wsum != 0.0f) ? (1.0f / wsum) : 1.0f;
            float* out = tmp.data() + (static_cast<size_t>(y) * dw + x) * 4;
            out[0] = acc[0] * inv;
            out[1] = acc[1] * inv;
            out[2] = acc[2] * inv;
            out[3] = acc[3] * inv;
        }
    }
    for (int y = 0; y < dh; ++y) {
        const float cy = (static_cast<float>(y) + 0.5f) * ry - 0.5f;
        const int y_start = static_cast<int>(std::floor(cy - kA * filter_scale_y));
        const int y_end = static_cast<int>(std::ceil(cy + kA * filter_scale_y));
        uint8_t* out = dst + static_cast<size_t>(y) * dw * 4;
        for (int x = 0; x < dw; ++x) {
            float acc[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            float wsum = 0.0f;
            for (int sy = y_start; sy <= y_end; ++sy) {
                const float w = LanczosKernel((static_cast<float>(sy) - cy) / filter_scale_y, kA);
                if (w == 0.0f) continue;
                const int csy = std::clamp(sy, 0, sh - 1);
                const float* p = tmp.data() + (static_cast<size_t>(csy) * dw + x) * 4;
                acc[0] += p[0] * w;
                acc[1] += p[1] * w;
                acc[2] += p[2] * w;
                acc[3] += p[3] * w;
                wsum += w;
            }
            const float inv = (wsum != 0.0f) ? (1.0f / wsum) : 1.0f;
            out[x * 4 + 0] = ClampByte(acc[0] * inv);
            out[x * 4 + 1] = ClampByte(acc[1] * inv);
            out[x * 4 + 2] = ClampByte(acc[2] * inv);
            out[x * 4 + 3] = ClampByte(acc[3] * inv);
        }
    }
}

void SampleBilinearF(const uint8_t* src, int w, int h, float fx, float fy, float out[3]) {
    fx = std::clamp(fx, 0.0f, static_cast<float>(w - 1));
    fy = std::clamp(fy, 0.0f, static_cast<float>(h - 1));
    const int x0 = static_cast<int>(std::floor(fx));
    const int y0 = static_cast<int>(std::floor(fy));
    const int x1 = std::min(x0 + 1, w - 1);
    const int y1 = std::min(y0 + 1, h - 1);
    const float wx = fx - static_cast<float>(x0);
    const float wy = fy - static_cast<float>(y0);
    const uint8_t* p00 = SampleClamped(src, w, h, x0, y0);
    const uint8_t* p10 = SampleClamped(src, w, h, x1, y0);
    const uint8_t* p01 = SampleClamped(src, w, h, x0, y1);
    const uint8_t* p11 = SampleClamped(src, w, h, x1, y1);
    for (int c = 0; c < 3; ++c) {
        const float top = p00[c] + (p10[c] - p00[c]) * wx;
        const float bot = p01[c] + (p11[c] - p01[c]) * wx;
        out[c] = top + (bot - top) * wy;
    }
}

}  // namespace

GpuCapabilities QueryCapabilities(SDL_Window* window, SDL_Renderer* renderer) {
    GpuCapabilities cap;
    if (const char* vdrv = SDL_GetCurrentVideoDriver()) cap.video_driver = vdrv;
    if (const char* adrv = SDL_GetCurrentAudioDriver()) cap.audio_driver = adrv;
    if (renderer != nullptr) {
        if (const char* rname = SDL_GetRendererName(renderer)) cap.renderer_name = rname;
        const SDL_PropertiesID props = SDL_GetRendererProperties(renderer);
        if (props != 0) {
            const Sint64 max_tex = SDL_GetNumberProperty(props, SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 4096);
            if (max_tex >= 256) cap.max_texture_size = static_cast<int>(std::min<Sint64>(max_tex, 16384));
        }
        int vsync = 0;
        cap.supports_vsync = SDL_GetRenderVSync(renderer, &vsync);
    }
    if (window != nullptr) {
        cap.content_scale = SDL_GetWindowDisplayScale(window);
        const SDL_DisplayID did = SDL_GetDisplayForWindow(window);
        if (did != 0) {
            if (const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(did)) {
                cap.display_w = mode->w;
                cap.display_h = mode->h;
                if (mode->refresh_rate > 0.0f) cap.display_refresh_hz = mode->refresh_rate;
            }
        }
    }
    return cap;
}

void ResampleRgba(const uint8_t* src, int src_w, int src_h,
                  uint8_t* dst, int dst_w, int dst_h,
                  const std::string& filter) {
    if (!src || !dst || src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0) return;
    if (src_w == dst_w && src_h == dst_h) {
        std::memcpy(dst, src, static_cast<size_t>(src_w) * src_h * 4);
        return;
    }
    if (filter == "nearest") {
        ResampleNearest(src, src_w, src_h, dst, dst_w, dst_h);
    } else if (filter == "sharp-bilinear") {
        ResampleBilinear(src, src_w, src_h, dst, dst_w, dst_h, true);
    } else if (filter == "lanczos") {
        ResampleLanczos(src, src_w, src_h, dst, dst_w, dst_h);
    } else {
        ResampleBilinear(src, src_w, src_h, dst, dst_w, dst_h, false);
    }
}

void ApplyFxaaRgba(std::vector<uint8_t>& rgba, int width, int height,
                   int quality, std::vector<uint8_t>& scratch) {
    if (width < 4 || height < 4) return;
    const size_t bytes = static_cast<size_t>(width) * height * 4;
    if (rgba.size() < bytes) return;
    scratch.assign(rgba.begin(), rgba.begin() + static_cast<ptrdiff_t>(bytes));
    const uint8_t* src = scratch.data();
    static thread_local std::vector<float> luma;
    luma.resize(static_cast<size_t>(width) * height);
    for (size_t i = 0; i < luma.size(); ++i) luma[i] = Luma(src + i * 4);

    const float edge_threshold = quality == 0 ? 0.166f : (quality == 2 ? 0.063f : 0.125f);
    const float edge_threshold_min = quality == 0 ? 0.0625f : (quality == 2 ? 0.0312f : 0.045f);
    const float span_max = quality == 0 ? 4.0f : (quality == 2 ? 8.0f : 6.0f);
    constexpr float kReduceMul = 1.0f / 8.0f;
    constexpr float kReduceMin = 1.0f / 128.0f;

    for (int y = 1; y < height - 1; ++y) {
        for (int x = 1; x < width - 1; ++x) {
            const float* at = luma.data() + static_cast<size_t>(y) * width + x;
            const float lM = at[0];
            const float lNW = at[-width - 1];
            const float lNE = at[-width + 1];
            const float lSW = at[width - 1];
            const float lSE = at[width + 1];

            const float lMin = std::min(lM, std::min(std::min(lNW, lNE), std::min(lSW, lSE)));
            const float lMax = std::max(lM, std::max(std::max(lNW, lNE), std::max(lSW, lSE)));
            const float lRange = lMax - lMin;
            if (lRange < std::max(edge_threshold_min, lMax * edge_threshold)) {
                continue;
            }

            float dirX = -((lNW + lNE) - (lSW + lSE));
            float dirY = ((lNW + lSW) - (lNE + lSE));
            const float dirReduce = std::max((lNW + lNE + lSW + lSE) * (0.25f * kReduceMul), kReduceMin);
            const float rcpDirMin = 1.0f / (std::min(std::fabs(dirX), std::fabs(dirY)) + dirReduce);
            dirX = std::clamp(dirX * rcpDirMin, -span_max, span_max);
            dirY = std::clamp(dirY * rcpDirMin, -span_max, span_max);

            float a0[3], a1[3], b0[3], b1[3];
            SampleBilinearF(src, width, height, x + dirX * (1.0f / 3.0f - 0.5f), y + dirY * (1.0f / 3.0f - 0.5f), a0);
            SampleBilinearF(src, width, height, x + dirX * (2.0f / 3.0f - 0.5f), y + dirY * (2.0f / 3.0f - 0.5f), a1);
            SampleBilinearF(src, width, height, x + dirX * -0.5f, y + dirY * -0.5f, b0);
            SampleBilinearF(src, width, height, x + dirX * 0.5f, y + dirY * 0.5f, b1);

            const float rgbA[3] = {0.5f * (a0[0] + a1[0]), 0.5f * (a0[1] + a1[1]), 0.5f * (a0[2] + a1[2])};
            const float rgbB[3] = {rgbA[0] * 0.5f + 0.25f * (b0[0] + b1[0]),
                                   rgbA[1] * 0.5f + 0.25f * (b0[1] + b1[1]),
                                   rgbA[2] * 0.5f + 0.25f * (b0[2] + b1[2])};
            const float lumaB = (0.299f * rgbB[0] + 0.587f * rgbB[1] + 0.114f * rgbB[2]) * (1.0f / 255.0f);
            const float* final_rgb = (lumaB < lMin || lumaB > lMax) ? rgbA : rgbB;

            uint8_t* dst = rgba.data() + (static_cast<size_t>(y) * width + x) * 4;
            dst[0] = ClampByte(final_rgb[0]);
            dst[1] = ClampByte(final_rgb[1]);
            dst[2] = ClampByte(final_rgb[2]);
        }
    }
}

void ApplyColorGradeRgba(std::vector<uint8_t>& rgba, float brightness, float contrast, float gamma) {
    const float b = std::clamp(brightness, -0.5f, 0.5f);
    const float c = std::clamp(contrast, 0.5f, 2.0f);
    const float inv_g = 1.0f / std::clamp(gamma, 0.5f, 2.2f);
    if (std::fabs(b) < 0.001f && std::fabs(c - 1.0f) < 0.001f && std::fabs(inv_g - 1.0f) < 0.001f) {
        return;
    }
    std::array<uint8_t, 256> lut{};
    for (int i = 0; i < 256; ++i) {
        float v = static_cast<float>(i) / 255.0f;
        v = (v - 0.5f) * c + 0.5f + b;
        v = std::clamp(v, 0.0f, 1.0f);
        v = std::pow(v, inv_g);
        lut[static_cast<size_t>(i)] = ClampByte(v * 255.0f);
    }
    for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
        rgba[i + 0] = lut[rgba[i + 0]];
        rgba[i + 1] = lut[rgba[i + 1]];
        rgba[i + 2] = lut[rgba[i + 2]];
    }
}

void ApplyColourAdjustRgba(std::vector<uint8_t>& rgba, const ColourAdjust& colour) {
    if (colour_neutral(&colour)) return;
    ColourMatrix m;
    colour_matrix(&colour, &m);
    // Integer arithmetic: the gamma curve in 1/16 steps of a byte, the matrix in Q12.
    std::array<int32_t, 256> curve;
    for (int i = 0; i < 256; ++i) {
        curve[i] = static_cast<int32_t>(std::lround(std::pow(i / 255.0f, m.gamma) * 255.0f * 16.0f));
    }
    int32_t k[3][4];
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) k[i][j] = static_cast<int32_t>(std::lround(m.row[i][j] * 4096.0f));
        k[i][3] = static_cast<int32_t>(std::lround(m.row[i][3] * 255.0f * 65536.0f)) + 32768;  // + rounding
    }
    for (size_t p = 0; p + 3 < rgba.size(); p += 4) {
        const int32_t r = curve[rgba[p]], g = curve[rgba[p + 1]], b = curve[rgba[p + 2]];
        for (int i = 0; i < 3; ++i) {
            const int32_t v = (k[i][0] * r + k[i][1] * g + k[i][2] * b + k[i][3]) >> 16;
            rgba[p + i] = static_cast<uint8_t>(std::clamp(v, 0, 255));
        }
    }
}

void ScreenTarget::Reset() {
    if (texture_ != nullptr) {
        SDL_DestroyTexture(texture_);
        texture_ = nullptr;
    }
    if (staging_ != nullptr) SDL_ReleaseGPUTransferBuffer(device_, staging_);
    staging_ = nullptr;
    staging_bytes_ = 0;
    device_ = nullptr;
    tex_w_ = tex_h_ = 0;
    last_keep_.reset();
    last_signature_.clear();
}

bool ScreenTarget::Upload(SDL_Renderer* renderer, const uint8_t* pixels, int w, int h) {
    auto* device = static_cast<SDL_GPUDevice*>(SDL_GetPointerProperty(SDL_GetRendererProperties(renderer),
                                                                      SDL_PROP_RENDERER_GPU_DEVICE_POINTER, nullptr));
    auto* texture = static_cast<SDL_GPUTexture*>(SDL_GetPointerProperty(SDL_GetTextureProperties(texture_),
                                                                        SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
    if (device == nullptr || texture == nullptr) return SDL_UpdateTexture(texture_, nullptr, pixels, w * 4);

    const size_t bytes = static_cast<size_t>(w) * h * 4;
    if (staging_ == nullptr || staging_bytes_ != bytes || device_ != device) {
        if (staging_ != nullptr) SDL_ReleaseGPUTransferBuffer(device_, staging_);
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = static_cast<Uint32>(bytes);
        device_ = device;
        staging_ = SDL_CreateGPUTransferBuffer(device, &info);
        staging_bytes_ = bytes;
        if (staging_ == nullptr) return false;
    }
    // cycle: a buffer (and texture) the GPU still reads is left alone and another one taken, with no wait.
    void* at = SDL_MapGPUTransferBuffer(device, staging_, true);
    if (at == nullptr) return false;
    std::memcpy(at, pixels, bytes);
    SDL_UnmapGPUTransferBuffer(device, staging_);
    // Submitted before the renderer's own command buffer (at present), so this frame's draws see the new picture.
    SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(device);
    if (commands == nullptr) return false;
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTextureTransferInfo from{};
    from.transfer_buffer = staging_;
    SDL_GPUTextureRegion to{};
    to.texture = texture;
    to.w = static_cast<Uint32>(w);
    to.h = static_cast<Uint32>(h);
    to.d = 1;
    SDL_UploadToGPUTexture(copy, &from, &to, true);
    SDL_EndGPUCopyPass(copy);
    return SDL_SubmitGPUCommandBuffer(commands);
}

Resolution InternalSize(int src_w, int src_h, const Settings& settings, int max_tex_dim) {
    Resolution internal;
    if (settings.resolution_mode == "custom") {
        internal.width = std::clamp(settings.custom_internal_w, kMinInternalDim, max_tex_dim);
        internal.height = std::clamp(settings.custom_internal_h, kMinInternalDim, max_tex_dim);
    } else if (settings.resolution_mode == "native") {
        internal.width = std::min(src_w, max_tex_dim);
        internal.height = std::min(src_h, max_tex_dim);
    } else {
        // Above 1x the native renderer already drew the picture at --scale (fixed when the game started), so it is
        // shown as it comes. Dividing by the current setting broke when the setting changed during a game.
        internal = ComputeInternalResolution(src_w, src_h, std::min(NormalizeRenderScale(settings.render_scale), 1.0),
                                             max_tex_dim);
    }
    return internal;
}

bool ScreenTarget::Update(SDL_Renderer* renderer,
                          const std::shared_ptr<const std::vector<uint8_t>>& pixels,
                          int src_w, int src_h,
                          const Settings& settings,
                          int max_tex_dim,
                          int dst_hint_w, int dst_hint_h,
                          bool gpu_resize) {
    if (!pixels || src_w <= 0 || src_h <= 0) return true;
    const size_t expected = static_cast<size_t>(src_w) * static_cast<size_t>(src_h) * 4;
    if (pixels->size() < expected) return true;

    const double rs = NormalizeRenderScale(settings.render_scale);
    const Resolution internal = InternalSize(src_w, src_h, settings, max_tex_dim);

    char sig[256];
    std::snprintf(sig, sizeof sig, "%dx%d|%.1f|%s|%d|%s|%d|%.2f|%.2f|%.2f",
                  internal.width, internal.height, rs,
                  settings.aa_mode.c_str(), settings.aa_quality,
                  settings.scaling_filter.c_str(), settings.post_processing ? 1 : 0,
                  settings.brightness, settings.contrast, settings.gamma);
    std::string signature(sig);
    for (const ColourControl& c : kColourControls) signature += '|' + std::to_string(settings.colour.*c.value);
    // The window scales on the GPU: PIXELART is sharp bilinear (crisp texels, smooth edges between them).
    // Shrinking needs plain linear.
    const bool enlarging = dst_hint_w >= internal.width && dst_hint_h >= internal.height;
    const SDL_ScaleMode mode = settings.scaling_filter == "nearest" ? SDL_SCALEMODE_NEAREST
                               : settings.scaling_filter == "sharp-bilinear" && enlarging ? SDL_SCALEMODE_PIXELART
                                                                                         : SDL_SCALEMODE_LINEAR;
    // Lanczos has no GPU sampler: resample to the size on screen (CPU, costly).
    Resolution target = internal;
    if (settings.scaling_filter == "lanczos" && dst_hint_w > internal.width && dst_hint_h > internal.height) {
        target.width = std::min(dst_hint_w, max_tex_dim);
        target.height = std::min(dst_hint_h, max_tex_dim);
        signature += "|L" + std::to_string(target.width) + "x" + std::to_string(target.height);
    }

    if (pixels == last_keep_ && signature == last_signature_ && texture_ != nullptr) {
        SDL_SetTextureScaleMode(texture_, mode);
        return true;
    }

    src_w_ = src_w;
    src_h_ = src_h;
    internal_w_ = internal.width;
    internal_h_ = internal.height;

    const bool need_resample = !gpu_resize && (target.width != src_w || target.height != src_h);
    const bool need_fxaa = (settings.aa_mode == "fxaa");
    // Neutral values change nothing: without this the frame was still copied to work_ before the upload.
    const bool need_grade = settings.post_processing &&
                            (settings.brightness != 0.0f || settings.contrast != 1.0f || settings.gamma != 1.0f);
    const bool need_colour = !colour_neutral(&settings.colour);

    const uint8_t* upload_ptr = pixels->data();
    int upload_w = src_w;
    int upload_h = src_h;

    if (need_resample || need_fxaa || need_grade || need_colour) {
        if (need_resample) {
            work_.resize(static_cast<size_t>(target.width) * target.height * 4);
            ResampleRgba(pixels->data(), src_w, src_h, work_.data(), target.width, target.height,
                         settings.scaling_filter);
            upload_w = target.width;
            upload_h = target.height;
        } else {
            work_.assign(pixels->begin(), pixels->begin() + static_cast<ptrdiff_t>(expected));
        }

        if (need_fxaa) {
            ApplyFxaaRgba(work_, upload_w, upload_h, settings.aa_quality, scratch_);
        }
        if (need_grade) {
            ApplyColorGradeRgba(work_, settings.brightness, settings.contrast, settings.gamma);
        }
        ApplyColourAdjustRgba(work_, settings.colour);
        upload_ptr = work_.data();
    }

    if (texture_ == nullptr || tex_w_ != upload_w || tex_h_ != upload_h) {
        if (texture_ != nullptr) SDL_DestroyTexture(texture_);
        texture_ = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                     upload_w, upload_h);
        if (texture_ == nullptr) {
            tex_w_ = tex_h_ = 0;
            return false;
        }
        tex_w_ = upload_w;
        tex_h_ = upload_h;
    }

    SDL_SetTextureScaleMode(texture_, mode);

    if (!Upload(renderer, upload_ptr, upload_w, upload_h)) {
        return false;
    }

    last_keep_ = pixels;
    last_signature_ = signature;
    return true;
}

}  // namespace linux_port
