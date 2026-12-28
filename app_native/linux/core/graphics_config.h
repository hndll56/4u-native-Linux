// Pure graphics configuration helpers: render scale math (0.2x..4.0x, step 0.1x),
// overflow-safe internal resolution calculation, GPU capability validation, VRAM estimation,
// presets, and aspect ratio helpers. No SDL/Vulkan dependencies so unit tests run everywhere.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace linux_port {

// 3D resolution: 1x (0%) to 4.5x (100%, 1800x1080), in the native renderer's own steps of 1/8. Below 1x the
// renderer still drew at 1x and the CPU shrank the picture afterwards (slower, not faster), so it is gone.
inline constexpr double kRenderScaleMin = 1.0;
inline constexpr double kRenderScaleMax = 10.0;  // (the renderer's own limit, mh4n kScaleEighthsMax)
inline constexpr double kRenderScaleStep = 0.125;
inline constexpr double kRenderScaleDefault = 1.0;

inline constexpr int kBaseTopWidth = 400;
inline constexpr int kBaseTopHeight = 240;
inline constexpr int kBaseBottomWidth = 320;
inline constexpr int kBaseBottomHeight = 240;

inline constexpr int kMinInternalDim = 16;
inline constexpr int kDefaultMaxTextureDim = 4096;

struct Resolution {
    int width = 0;
    int height = 0;
    bool clamped = false;
};

struct ResolutionWarning {
    bool high_gpu_load = false;
    bool high_memory = false;
    bool exceeded_max_dim = false;
    double estimated_mb = 0.0;
    std::string message;
};

// Snaps scale to eighths and clamps to [1.0, 10.0].
// Non-finite inputs return kRenderScaleDefault (1.0).
inline double NormalizeRenderScale(double scale) {
    if (!std::isfinite(scale)) return kRenderScaleDefault;
    const double clamped = std::clamp(scale, kRenderScaleMin, kRenderScaleMax);
    const double snapped = std::round(clamped * 8.0) / 8.0;
    return std::clamp(snapped, kRenderScaleMin, kRenderScaleMax);
}

// The whole-number scale kept in the settings' old "scale" key (memory estimate and older files).
inline int NativeSupersampleFactor(double render_scale) {
    const double s = NormalizeRenderScale(render_scale);
    if (s <= 1.0 + 1e-6) return 1;
    return std::clamp(static_cast<int>(std::ceil(s - 1e-6)), 1, 5);
}

// mh4n's --scale takes eighths, so the chosen scale is passed as it is (2.5 renders 2.5x, not 3x).
inline std::string NativeScaleText(double render_scale) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%g", NormalizeRenderScale(render_scale));
    return buf;
}

// The "3D resolution" slider: 0..100 % over kRenderScaleMin..kRenderScaleMax.
inline double PercentToScale(int percent) {
    return NormalizeRenderScale(kRenderScaleMin +
                                std::clamp(percent, 0, 100) / 100.0 * (kRenderScaleMax - kRenderScaleMin));
}

inline int ScaleToPercent(double scale) {
    return static_cast<int>(std::lround((NormalizeRenderScale(scale) - kRenderScaleMin) /
                                        (kRenderScaleMax - kRenderScaleMin) * 100.0));
}

// Computes exact internal render target dimensions from base dimensions and scale.
// Protects against overflow, non-positive sizes, and GPU max texture dimensions.
inline Resolution ComputeInternalResolution(int base_w, int base_h, double scale,
                                            int max_dim = kDefaultMaxTextureDim) {
    if (base_w <= 0 || base_h <= 0) return {kMinInternalDim, kMinInternalDim, true};
    const int safe_max = std::max(max_dim, kMinInternalDim);
    const double s = NormalizeRenderScale(scale);
    const double raw_w = std::round(static_cast<double>(base_w) * s);
    const double raw_h = std::round(static_cast<double>(base_h) * s);

    double w = std::max(raw_w, static_cast<double>(kMinInternalDim));
    double h = std::max(raw_h, static_cast<double>(kMinInternalDim));
    bool clamped = (w != raw_w || h != raw_h);

    if (w > safe_max || h > safe_max) {
        const double ratio = std::min(static_cast<double>(safe_max) / w,
                                      static_cast<double>(safe_max) / h);
        w = std::max(std::floor(w * ratio), static_cast<double>(kMinInternalDim));
        h = std::max(std::floor(h * ratio), static_cast<double>(kMinInternalDim));
        clamped = true;
    }

    return {static_cast<int>(w), static_cast<int>(h), clamped};
}

// Rough GPU memory estimate (RGBA8 render targets, double-buffered + FXAA/post scratch).
inline ResolutionWarning EvaluateScaleImpact(double scale, int base_top_w = kBaseTopWidth,
                                             int base_top_h = kBaseTopHeight,
                                             int max_dim = kDefaultMaxTextureDim) {
    ResolutionWarning warn;
    const double s = NormalizeRenderScale(scale);
    const int native_n = NativeSupersampleFactor(s);
    const Resolution top = ComputeInternalResolution(base_top_w, base_top_h, s, max_dim);
    const Resolution bot = ComputeInternalResolution(kBaseBottomWidth, kBaseBottomHeight, s, max_dim);

    // Native renderer targets + readback buffers + compositor scratch buffers.
    const double native_bytes =
        static_cast<double>(base_top_w) * native_n * base_top_h * native_n * 4.0 * 6.0 +
        static_cast<double>(kBaseBottomWidth) * native_n * kBaseBottomHeight * native_n * 4.0 * 4.0;
    const double post_bytes =
        (static_cast<double>(top.width) * top.height + static_cast<double>(bot.width) * bot.height) * 4.0 * 4.0;
    warn.estimated_mb = (native_bytes + post_bytes) / (1024.0 * 1024.0);
    warn.exceeded_max_dim = top.clamped || bot.clamped;

    if (s >= 3.0) {
        warn.high_gpu_load = true;
        warn.high_memory = true;
        warn.message = "Very high render scale (>= 3.0x): significantly increases GPU load and VRAM usage.";
    } else if (s >= 2.0) {
        warn.high_gpu_load = true;
        warn.message = "High render scale (>= 2.0x): may reduce frame rate on integrated or older GPUs.";
    }
    if (warn.exceeded_max_dim) {
        warn.message = "Requested scale exceeded GPU texture limit and was safely clamped.";
    }
    return warn;
}

// Parses aspect ratio target. Returns <= 0.0 for "original" or "stretch" (handled by caller).
inline double ParseAspectRatio(const std::string& aspect, int custom_w = 16, int custom_h = 9) {
    if (aspect == "4:3") return 4.0 / 3.0;
    if (aspect == "16:9") return 16.0 / 9.0;
    if (aspect == "16:10") return 16.0 / 10.0;
    if (aspect == "21:9") return 21.0 / 9.0;
    if (aspect == "custom" && custom_w > 0 && custom_h > 0) {
        return std::clamp(static_cast<double>(custom_w) / static_cast<double>(custom_h), 0.25, 6.0);
    }
    return 0.0;
}

// Formats a scale like "1x", "2.5x", "3.625x".
inline std::string FormatScale(double scale) {
    return NativeScaleText(scale) + "x";
}

// Validates a positive output window resolution.
inline bool IsValidOutputResolution(int w, int h) {
    return w >= 320 && h >= 240 && w <= 16384 && h <= 16384;
}

// Frame limiter interval in nanoseconds (0 = unlimited).
inline uint64_t FrameLimitIntervalNs(int fps_limit) {
    if (fps_limit <= 0) return 0;
    return static_cast<uint64_t>(1000000000ULL / static_cast<uint64_t>(std::clamp(fps_limit, 15, 360)));
}

}  // namespace linux_port
